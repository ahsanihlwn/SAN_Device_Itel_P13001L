/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Portable, freestanding continuous fuel-gauge SOC estimator for MT6789.
 * Combines stock DTBO OCV/R_bat curves, MT6358/MT6366 coulomb counter deltas,
 * SC89890H charge-termination status, and CRC32-protected persistent state.
 */
#ifndef MTK_BAT_BATTERY_ESTIMATOR_H_
#define MTK_BAT_BATTERY_ESTIMATOR_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MTK_BAT_PERSIST_MAGIC   0x50313342U /* 'MTB1' */
#define MTK_BAT_PERSIST_VERSION 1U

/* Match Windows poclass.h PowerState bits exactly (verified against WDK 10.0.26100.0). */
#define MTK_BAT_WIN_BAT_POWER_ON_LINE 0x00000001U
#define MTK_BAT_WIN_BAT_DISCHARGING   0x00000002U
#define MTK_BAT_WIN_BAT_CHARGING      0x00000004U
#define MTK_BAT_WIN_BAT_CRITICAL      0x00000008U

typedef enum {
  MTK_BAT_ANCHOR_NONE = 0,
  MTK_BAT_ANCHOR_PERSIST_CONTINUOUS = 1,
  MTK_BAT_ANCHOR_OCV_RTC_BLENDED = 2,
  MTK_BAT_ANCHOR_OCV_LIVE = 3,
  MTK_BAT_ANCHOR_CHRG_DONE_FULL = 4,
  MTK_BAT_ANCHOR_MANUAL_OCV = 5
} MTK_BAT_ANCHOR_SOURCE;

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint32_t profile_id;
  uint32_t qmax_uah;
  uint32_t remaining_uah;
  int32_t  last_car_units;
  uint64_t saved_unix_sec;
  uint32_t charger_policy_mode;
  uint32_t crc32;
} MTK_BAT_PERSIST_STATE;

typedef struct {
  uint32_t vbat_mv;           /* Live PMIC BATADC (or charger BATV fallback) in mV */
  int32_t  ibat_ma_x10;       /* Signed live gauge current in 0.1 mA (+chg, -dischg) */
  int32_t  car_units;         /* Signed gauge coulomb counter in stock units (100 uAh/unit) */
  int32_t  temp_deci_c;       /* Battery temperature in 0.1 C (valid if temp_valid != 0) */
  uint8_t  vbat_valid;
  uint8_t  gauge_valid;       /* ibat_ma_x10 and car_units valid */
  uint8_t  temp_valid;
  uint8_t  vbus_present;      /* SC89890H VBUS_GD && PG_STAT */
  uint8_t  chrg_stat;         /* SC89890H REG0B[4:3]: 0=not chg, 1=pre, 2=fast, 3=done */
  uint8_t  rtc_soc_pct;       /* PMIC RTC_AL_MTH[14:8] (0..100, or 0xFF invalid) */
  uint8_t  con0_soc_pct;      /* PMIC FG_INFO_CON0[6:0] (0..100, or 0xFF invalid) */
  uint8_t  reserved;
  uint64_t monotonic_ms;      /* Monotonic time in ms */
  uint64_t wall_unix_sec;     /* Wall clock seconds (0 if unavailable) */
} MTK_BAT_HW_SAMPLE;

typedef struct {
  uint32_t power_state;       /* MTK_BAT_WIN_BAT_* bitmask */
  uint32_t designed_mwh;
  uint32_t full_charged_mwh;
  uint32_t remaining_mwh;
  uint32_t voltage_mv;
  int32_t  rate_mw;           /* Signed mW (+charging, -discharging, 0 idle) */
  uint32_t soc_permille;      /* 0..1000 */
  uint32_t soc_percent;       /* 0..100 */
  uint32_t temp_deci_kelvin;  /* 0.1 K (0 if temp invalid) */
  uint32_t estimated_sec;     /* 0xFFFFFFFF if unknown/charging */
  uint8_t  rate_valid;
  uint8_t  temp_valid;
  uint8_t  status_valid;
  uint8_t  reserved;
} MTK_BAT_WINDOWS_STATUS;

typedef struct {
  uint32_t initialized;
  uint32_t profile_id;
  uint32_t qmax_uah;
  uint32_t remaining_uah;
  uint32_t ui_soc_permille;
  uint32_t ocv_mv_x10;
  uint32_t ocv_soc_permille;
  int32_t  last_car_units;
  uint64_t last_monotonic_ms;
  uint64_t last_ocv_nudge_ms;
  uint32_t anchor_source;
  uint32_t car_resync_count;
  uint32_t low_volt_streak;
  uint32_t critical_active;
  uint32_t sample_count;
  MTK_BAT_HW_SAMPLE last_sample;
} MTK_BAT_ESTIMATOR;

uint32_t Mtk6366BatPersistCrc32(const MTK_BAT_PERSIST_STATE *state);
int Mtk6366BatPersistValidate(const MTK_BAT_PERSIST_STATE *state);
void Mtk6366BatPersistBuild(const MTK_BAT_ESTIMATOR *est, uint64_t wall_unix_sec,
                        uint32_t charger_policy_mode, MTK_BAT_PERSIST_STATE *out);

int Mtk6366BatEstInit(MTK_BAT_ESTIMATOR *est, uint32_t profile_id,
                  const MTK_BAT_PERSIST_STATE *persisted,
                  const MTK_BAT_HW_SAMPLE *sample);

int Mtk6366BatEstUpdate(MTK_BAT_ESTIMATOR *est, const MTK_BAT_HW_SAMPLE *sample);

int Mtk6366BatEstForceReanchorOcv(MTK_BAT_ESTIMATOR *est, const MTK_BAT_HW_SAMPLE *sample);

int Mtk6366BatEstBuildWindowsStatus(const MTK_BAT_ESTIMATOR *est,
                                MTK_BAT_WINDOWS_STATUS *out);

#ifdef __cplusplus
}
#endif

#endif /* MTK_BAT_BATTERY_ESTIMATOR_H_ */
