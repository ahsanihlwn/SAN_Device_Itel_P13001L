/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkBatteryEstimator.h"
#include "MtkBatteryProfileData.h"

#define MTK_BAT_CAR_UAH_PER_UNIT      100LL
#define MTK_BAT_MAX_PERSIST_GAP_SEC   (7ULL * 24ULL * 3600ULL)
#define MTK_BAT_MAX_PLAUSIBLE_MA      6000LL
#define MTK_BAT_LOW_VOLT_WARN_MV      3450U
#define MTK_BAT_LOW_VOLT_CRIT_MV      3350U
#define MTK_BAT_FULL_VOLT_MIN_MV      4340U
#define MTK_BAT_OCV_NUDGE_INTERVAL_MS 30000ULL

static uint32_t CalcCrc32Bytes(const uint8_t *data, uint32_t len) {
  uint32_t crc = 0xFFFFFFFFU;
  uint32_t i, b;
  for (i = 0; i < len; ++i) {
    crc ^= data[i];
    for (b = 0; b < 8U; ++b) {
      uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
      crc = (crc >> 1) ^ (0xEDB88320U & mask);
    }
  }
  return ~crc;
}

uint32_t Mtk6366BatPersistCrc32(const MTK_BAT_PERSIST_STATE *state) {
  if (!state) return 0U;
  /* Hash all fields preceding crc32. */
  return CalcCrc32Bytes((const uint8_t *)state,
                        (uint32_t)((const uint8_t *)&state->crc32 - (const uint8_t *)state));
}

int Mtk6366BatPersistValidate(const MTK_BAT_PERSIST_STATE *state) {
  if (!state) return 0;
  if (state->magic != MTK_BAT_PERSIST_MAGIC || state->version != MTK_BAT_PERSIST_VERSION) return 0;
  if (state->profile_id > 1U) return 0;
  if (state->qmax_uah < 2000000U || state->qmax_uah > 20000000U) return 0;
  if (state->remaining_uah > state->qmax_uah) return 0;
  if (state->crc32 != Mtk6366BatPersistCrc32(state)) return 0;
  return 1;
}

void Mtk6366BatPersistBuild(const MTK_BAT_ESTIMATOR *est, uint64_t wall_unix_sec,
                        uint32_t charger_policy_mode, MTK_BAT_PERSIST_STATE *out) {
  if (!est || !out || !est->initialized) return;
  out->magic = MTK_BAT_PERSIST_MAGIC;
  out->version = MTK_BAT_PERSIST_VERSION;
  out->profile_id = est->profile_id;
  out->qmax_uah = est->qmax_uah;
  out->remaining_uah = est->remaining_uah;
  out->last_car_units = est->last_car_units;
  out->saved_unix_sec = wall_unix_sec;
  out->charger_policy_mode = charger_policy_mode;
  out->crc32 = Mtk6366BatPersistCrc32(out);
}

static uint32_t UahToPermille(uint32_t rem_uah, uint32_t qmax_uah) {
  uint64_t p;
  if (qmax_uah == 0U) return 0U;
  if (rem_uah >= qmax_uah) return 1000U;
  p = ((uint64_t)rem_uah * 1000ULL + (qmax_uah / 2U)) / qmax_uah;
  return p > 1000ULL ? 1000U : (uint32_t)p;
}

static uint32_t PermilleToUah(uint32_t permille, uint32_t qmax_uah) {
  if (permille >= 1000U) return qmax_uah;
  return (uint32_t)(((uint64_t)permille * (uint64_t)qmax_uah) / 1000ULL);
}

static uint32_t AbsDiffU32(uint32_t a, uint32_t b) {
  return a > b ? (a - b) : (b - a);
}

static int64_t ClampI64(int64_t v, int64_t lo, int64_t hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

int Mtk6366BatEstInit(MTK_BAT_ESTIMATOR *est, uint32_t profile_id,
                  const MTK_BAT_PERSIST_STATE *persisted,
                  const MTK_BAT_HW_SAMPLE *sample) {
  int32_t temp_c;
  int32_t ibat;
  uint32_t qmax_uah;
  uint32_t ocv_mv_x10 = 0, ocv_soc = 500U;
  uint32_t anchor_soc = 500U;
  uint32_t rem_uah;
  int ocv_ok;
  int used_persist = 0;

  if (!est || !sample || !sample->vbat_valid || sample->vbat_mv < 2500U || sample->vbat_mv > 4600U) {
    return 0;
  }

  est->initialized = 0U;
  est->profile_id = profile_id > 1U ? 1U : profile_id;
  temp_c = sample->temp_valid ? sample->temp_deci_c : 250;
  ibat = sample->gauge_valid ? sample->ibat_ma_x10 : 0;
  qmax_uah = Mtk6366BatProfileQmaxUah(est->profile_id, temp_c);
  if (qmax_uah == 0U) return 0;

  ocv_ok = Mtk6366BatCompensateOcv(est->profile_id, temp_c, sample->vbat_mv, ibat,
                               MTK_BAT_DTBO_METER_MOHM, &ocv_mv_x10, &ocv_soc);
  if (!ocv_ok) return 0;

  /* 1. Try continuous restoration from verified persisted checkpoint + hardware CAR delta. */
  if (persisted && Mtk6366BatPersistValidate(persisted) && persisted->profile_id == est->profile_id) {
    int gap_ok = 1;
    uint64_t dt_sec = 0ULL;
    if (sample->wall_unix_sec > 0ULL && persisted->saved_unix_sec > 0ULL) {
      if (sample->wall_unix_sec < persisted->saved_unix_sec) {
        gap_ok = 0;
      } else {
        dt_sec = sample->wall_unix_sec - persisted->saved_unix_sec;
        if (dt_sec > MTK_BAT_MAX_PERSIST_GAP_SEC) gap_ok = 0;
      }
    }
    if (gap_ok) {
      int64_t cand_uah = (int64_t)persisted->remaining_uah;
      int car_ok = 1;
      if (sample->gauge_valid) {
        int64_t delta_units = (int64_t)sample->car_units - (int64_t)persisted->last_car_units;
        int64_t delta_uah = delta_units * MTK_BAT_CAR_UAH_PER_UNIT;
        int64_t abs_delta = delta_uah < 0 ? -delta_uah : delta_uah;
        int64_t max_uah = (dt_sec > 0ULL)
                              ? (int64_t)((dt_sec * (uint64_t)MTK_BAT_MAX_PLAUSIBLE_MA * 1000ULL) / 3600ULL) + 150000LL
                              : (int64_t)(qmax_uah / 4U);
        if (abs_delta <= max_uah) {
          cand_uah = ClampI64(cand_uah + delta_uah, 0LL, (int64_t)qmax_uah);
        } else {
          /* Coulomb counter likely reset across power cycle; check if saved SOC alone still matches OCV. */
          car_ok = 0;
        }
      }
      {
        uint32_t cand_soc = UahToPermille((uint32_t)cand_uah, qmax_uah);
        /* Require persisted estimate to agree within +/-15% of live IR-compensated OCV
         * (tighter +/-8% if CAR was reset across boot) so offline Android charging/discharging
         * never leaves Windows with a stale SOC. */
        uint32_t tol = car_ok ? 150U : 80U;
        if (AbsDiffU32(cand_soc, ocv_soc) <= tol) {
          rem_uah = (uint32_t)cand_uah;
          anchor_soc = cand_soc;
          est->anchor_source = MTK_BAT_ANCHOR_PERSIST_CONTINUOUS;
          used_persist = 1;
        }
      }
    }
  }

  /* 2. Fresh anchor from Charge-Done, RTC+OCV cross-check, or pure live IR-compensated OCV. */
  if (!used_persist) {
    if (sample->vbus_present && sample->chrg_stat == 3U && sample->vbat_mv >= MTK_BAT_FULL_VOLT_MIN_MV) {
      anchor_soc = 1000U;
      rem_uah = qmax_uah;
      est->anchor_source = MTK_BAT_ANCHOR_CHRG_DONE_FULL;
    } else if (sample->rtc_soc_pct >= 1U && sample->rtc_soc_pct <= 100U &&
               AbsDiffU32((uint32_t)sample->rtc_soc_pct * 10U, ocv_soc) <= 80U) {
      anchor_soc = (uint32_t)sample->rtc_soc_pct * 10U;
      rem_uah = PermilleToUah(anchor_soc, qmax_uah);
      est->anchor_source = MTK_BAT_ANCHOR_OCV_RTC_BLENDED;
    } else {
      anchor_soc = ocv_soc;
      rem_uah = PermilleToUah(anchor_soc, qmax_uah);
      est->anchor_source = MTK_BAT_ANCHOR_OCV_LIVE;
    }
  }

  est->qmax_uah = qmax_uah;
  est->remaining_uah = rem_uah;
  est->ui_soc_permille = anchor_soc;
  est->ocv_mv_x10 = ocv_mv_x10;
  est->ocv_soc_permille = ocv_soc;
  est->last_car_units = sample->gauge_valid ? sample->car_units : 0;
  est->last_monotonic_ms = sample->monotonic_ms;
  est->last_ocv_nudge_ms = sample->monotonic_ms;
  est->car_resync_count = 0U;
  est->low_volt_streak = 0U;
  est->critical_active = (anchor_soc <= 30U && !sample->vbus_present) ? 1U : 0U;
  est->sample_count = 1U;
  est->last_sample = *sample;
  est->initialized = 1U;
  return 1;
}

int Mtk6366BatEstUpdate(MTK_BAT_ESTIMATOR *est, const MTK_BAT_HW_SAMPLE *sample) {
  int32_t temp_c;
  int32_t ibat;
  uint32_t ocv_mv_x10 = 0, ocv_soc = 0;
  uint64_t dt_ms;
  int64_t delta_uah = 0LL;
  int64_t new_uah;
  uint32_t raw_permille;

  if (!est || !est->initialized || !sample || !sample->vbat_valid ||
      sample->vbat_mv < 2500U || sample->vbat_mv > 4600U) {
    return 0;
  }
  if (sample->monotonic_ms < est->last_monotonic_ms) return 0;

  dt_ms = sample->monotonic_ms - est->last_monotonic_ms;
  temp_c = sample->temp_valid ? sample->temp_deci_c : 250;
  ibat = sample->gauge_valid ? sample->ibat_ma_x10 : 0;

  if (Mtk6366BatCompensateOcv(est->profile_id, temp_c, sample->vbat_mv, ibat,
                          MTK_BAT_DTBO_METER_MOHM, &ocv_mv_x10, &ocv_soc)) {
    est->ocv_mv_x10 = ocv_mv_x10;
    est->ocv_soc_permille = ocv_soc;
  }

  /* Integrate charge change from hardware coulomb counter with reset/wrap protection. */
  if (sample->gauge_valid) {
    int64_t car_delta = (int64_t)sample->car_units - (int64_t)est->last_car_units;
    int64_t car_uah = car_delta * MTK_BAT_CAR_UAH_PER_UNIT;
    int64_t abs_car_uah = car_uah < 0 ? -car_uah : car_uah;
    /* Max plausible change in dt_ms at 6 A plus 5000 uAh latch quantization margin. */
    int64_t max_step_uah = (int64_t)((dt_ms * (uint64_t)MTK_BAT_MAX_PLAUSIBLE_MA) / 3600ULL) + 5000LL;

    if (est->last_sample.gauge_valid && abs_car_uah <= max_step_uah) {
      delta_uah = car_uah;
    } else if (dt_ms > 0ULL && dt_ms <= 600000ULL) {
      /* Counter was reset or skipped; fall back to trapezoidal current integration for this tick. */
      int64_t avg_i_x10 = est->last_sample.gauge_valid
                              ? ((int64_t)est->last_sample.ibat_ma_x10 + (int64_t)ibat) / 2LL
                              : (int64_t)ibat;
      delta_uah = (avg_i_x10 * (int64_t)dt_ms) / 36000LL;
      if (est->last_sample.gauge_valid) est->car_resync_count++;
    }
    est->last_car_units = sample->car_units;
  }

  new_uah = ClampI64((int64_t)est->remaining_uah + delta_uah, 0LL, (int64_t)est->qmax_uah);

  /* Full-charge convergence when SC89890H reports Charge Termination Done at full voltage. */
  if (sample->vbus_present && sample->chrg_stat == 3U && sample->vbat_mv >= MTK_BAT_FULL_VOLT_MIN_MV) {
    int64_t step = (int64_t)(est->qmax_uah / 200U); /* +0.5% per tick */
    if (new_uah < (int64_t)est->qmax_uah) {
      new_uah = ClampI64(new_uah + step, 0LL, (int64_t)est->qmax_uah);
    }
  }

  /* Gentle drift correction against live OCV when battery is lightly loaded / relaxed. */
  if (sample->gauge_valid && ibat >= -3000 && ibat <= 3000 && sample->chrg_stat != 3U &&
      (sample->monotonic_ms - est->last_ocv_nudge_ms) >= MTK_BAT_OCV_NUDGE_INTERVAL_MS) {
    uint32_t est_permille = UahToPermille((uint32_t)new_uah, est->qmax_uah);
    if (AbsDiffU32(est->ocv_soc_permille, est_permille) > 60U) {
      int64_t nudge = (int64_t)(est->qmax_uah / 1000U); /* max 0.1% per 30s */
      if (est->ocv_soc_permille > est_permille) {
        new_uah = ClampI64(new_uah + nudge, 0LL, (int64_t)est->qmax_uah);
      } else {
        new_uah = ClampI64(new_uah - nudge, 0LL, (int64_t)est->qmax_uah);
      }
      est->last_ocv_nudge_ms = sample->monotonic_ms;
    }
  }

  /* Low-voltage safety tracking while discharging. */
  if ((!sample->vbus_present || (sample->gauge_valid && ibat < 0)) &&
      sample->vbat_mv <= MTK_BAT_LOW_VOLT_WARN_MV) {
    est->low_volt_streak++;
    if (est->low_volt_streak >= 3U) {
      uint32_t cap_permille = (sample->vbat_mv <= MTK_BAT_LOW_VOLT_CRIT_MV) ? 10U : 30U;
      uint32_t cap_uah = PermilleToUah(cap_permille, est->qmax_uah);
      if ((uint32_t)new_uah > cap_uah) {
        int64_t drop = (int64_t)(est->qmax_uah / 100U); /* -1% per tick toward safe floor */
        new_uah = ClampI64(new_uah - drop, (int64_t)cap_uah, (int64_t)est->qmax_uah);
      }
    }
  } else {
    est->low_volt_streak = 0U;
  }

  est->remaining_uah = (uint32_t)new_uah;
  raw_permille = UahToPermille(est->remaining_uah, est->qmax_uah);

  /* Monotonic UI smoothing: don't tick upward while actively discharging or downward while charging. */
  if (sample->gauge_valid && ibat < -500 && !sample->vbus_present) {
    if (raw_permille < est->ui_soc_permille) {
      est->ui_soc_permille = raw_permille;
    }
  } else if (sample->gauge_valid && ibat > 500 && sample->vbus_present) {
    if (raw_permille > est->ui_soc_permille) {
      est->ui_soc_permille = raw_permille;
    }
  } else {
    est->ui_soc_permille = raw_permille;
  }

  /* Keep non-zero 1% until truly empty / critical voltage to prevent false premature shutdown. */
  if (est->ui_soc_permille <= 30U && (!sample->vbus_present || (sample->gauge_valid && ibat < 0))) {
    est->critical_active = 1U;
  } else if (est->ui_soc_permille >= 50U || (sample->vbus_present && sample->gauge_valid && ibat > 0)) {
    est->critical_active = 0U;
  }

  est->last_monotonic_ms = sample->monotonic_ms;
  est->last_sample = *sample;
  est->sample_count++;
  return 1;
}

int Mtk6366BatEstForceReanchorOcv(MTK_BAT_ESTIMATOR *est, const MTK_BAT_HW_SAMPLE *sample) {
  int32_t temp_c, ibat;
  uint32_t ocv_mv_x10 = 0, ocv_soc = 0;
  if (!est || !est->initialized || !sample || !sample->vbat_valid) return 0;
  temp_c = sample->temp_valid ? sample->temp_deci_c : 250;
  ibat = sample->gauge_valid ? sample->ibat_ma_x10 : 0;
  if (!Mtk6366BatCompensateOcv(est->profile_id, temp_c, sample->vbat_mv, ibat,
                           MTK_BAT_DTBO_METER_MOHM, &ocv_mv_x10, &ocv_soc)) {
    return 0;
  }
  est->ocv_mv_x10 = ocv_mv_x10;
  est->ocv_soc_permille = ocv_soc;
  est->remaining_uah = PermilleToUah(ocv_soc, est->qmax_uah);
  est->ui_soc_permille = ocv_soc;
  est->anchor_source = MTK_BAT_ANCHOR_MANUAL_OCV;
  if (sample->gauge_valid) est->last_car_units = sample->car_units;
  est->last_monotonic_ms = sample->monotonic_ms;
  est->last_sample = *sample;
  return 1;
}

int Mtk6366BatEstBuildWindowsStatus(const MTK_BAT_ESTIMATOR *est,
                                MTK_BAT_WINDOWS_STATUS *out) {
  const MTK_BAT_HW_SAMPLE *s;
  uint32_t full_mwh, rem_mwh;
  uint32_t pstate = 0U;
  int32_t rate_mw = 0;
  uint8_t rate_valid = 0U;

  if (!est || !est->initialized || !out) return 0;
  s = &est->last_sample;

  full_mwh = (uint32_t)(((uint64_t)est->qmax_uah * (uint64_t)MTK_BAT_NOMINAL_MV) / 1000000ULL);
  if (full_mwh == 0U) return 0;
  rem_mwh = (uint32_t)(((uint64_t)est->ui_soc_permille * (uint64_t)full_mwh + 500ULL) / 1000ULL);
  if (rem_mwh > full_mwh) rem_mwh = full_mwh;

  if (s->gauge_valid && s->vbat_valid) {
    /* ibat_ma_x10 (0.1 mA) * vbat_mv (mV) / 10000 = mW */
    int64_t mw = ((int64_t)s->ibat_ma_x10 * (int64_t)s->vbat_mv) / 10000LL;
    if (mw > 100000LL) mw = 100000LL;
    if (mw < -100000LL) mw = -100000LL;
    rate_mw = (int32_t)mw;
    rate_valid = 1U;
  }

  if (s->vbus_present) {
    pstate |= MTK_BAT_WIN_BAT_POWER_ON_LINE;
    if (s->chrg_stat == 3U) {
      /* Charge complete: on AC power, neither charging nor discharging. */
    } else if (rate_valid) {
      if (rate_mw > 0) {
        pstate |= MTK_BAT_WIN_BAT_CHARGING;
      } else if (rate_mw < -100) {
        /* Plugged into weak/SDP port where system load exceeds input current. */
        pstate |= MTK_BAT_WIN_BAT_DISCHARGING;
      } else if (s->chrg_stat == 1U || s->chrg_stat == 2U) {
        pstate |= MTK_BAT_WIN_BAT_CHARGING;
      }
    } else if (s->chrg_stat == 1U || s->chrg_stat == 2U) {
      pstate |= MTK_BAT_WIN_BAT_CHARGING;
    }
  } else {
    pstate |= MTK_BAT_WIN_BAT_DISCHARGING;
    if (rate_valid && rate_mw > 0) {
      /* Unplugged cannot report positive charge rate. */
      rate_mw = 0;
    }
  }

  if (est->critical_active) {
    pstate |= MTK_BAT_WIN_BAT_CRITICAL;
  }

  out->power_state = pstate;
  out->designed_mwh = full_mwh;
  out->full_charged_mwh = full_mwh;
  out->remaining_mwh = rem_mwh;
  out->voltage_mv = s->vbat_valid ? s->vbat_mv : 0xFFFFFFFFU;
  out->rate_mw = rate_valid ? rate_mw : (int32_t)0x80000000U;
  out->soc_permille = est->ui_soc_permille;
  out->soc_percent = (est->ui_soc_permille + 5U) / 10U;
  if (out->soc_percent > 100U) out->soc_percent = 100U;
  out->temp_valid = s->temp_valid;
  out->temp_deci_kelvin = s->temp_valid ? (uint32_t)(s->temp_deci_c + 2732) : 0U;
  out->rate_valid = rate_valid;
  out->status_valid = 1U;
  out->reserved = 0U;

  if ((pstate & MTK_BAT_WIN_BAT_DISCHARGING) && rate_valid && rate_mw < -50) {
    uint64_t dis_mw = (uint64_t)(-(int64_t)rate_mw);
    uint64_t sec = ((uint64_t)rem_mwh * 3600ULL) / dis_mw;
    out->estimated_sec = sec > 0xFFFFFFFEULL ? 0xFFFFFFFEU : (uint32_t)sec;
  } else {
    out->estimated_sec = 0xFFFFFFFFU;
  }
  return 1;
}
