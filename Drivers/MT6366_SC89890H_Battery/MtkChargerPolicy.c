/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkChargerPolicy.h"

void Mtk6366Sc8989xDecodeSnapshot(const uint8_t regs[SC89890H_REG_COUNT],
                              SC89890H_DECODED *out) {
  uint32_t i;
  if (!regs || !out) return;
  for (i = 0; i < SC89890H_REG_COUNT; ++i) out->raw[i] = regs[i];

  out->chip_pn = (uint8_t)((regs[0x14] >> 3) & 0x07U);
  out->chip_rev = (uint8_t)(regs[0x14] & 0x03U);
  out->valid = (out->chip_pn == MTK_BAT_SC89890H_EXPECTED_PN) ? 1U : 0U;

  out->en_hiz = (uint8_t)((regs[0x00] >> 7) & 1U);
  out->en_ilim = (uint8_t)((regs[0x00] >> 6) & 1U);
  out->iinlim_ma = 100U + (uint32_t)(regs[0x00] & 0x3FU) * 50U;

  out->conv_rate = (uint8_t)((regs[0x02] >> 6) & 1U);
  out->otg_config = (uint8_t)((regs[0x03] >> 5) & 1U);
  out->chg_config = (uint8_t)((regs[0x03] >> 4) & 1U);
  out->ichg_ma = (uint32_t)(regs[0x04] & 0x7FU) * 60U;
  out->vreg_mv = 3840U + (uint32_t)((regs[0x06] >> 2) & 0x3FU) * 16U;
  out->watchdog_bits = (uint8_t)((regs[0x07] >> 4) & 0x03U);

  out->vbus_stat = (uint8_t)((regs[0x0B] >> 5) & 0x07U);
  out->chrg_stat = (uint8_t)((regs[0x0B] >> 3) & 0x03U);
  out->pg_stat = (uint8_t)((regs[0x0B] >> 2) & 1U);
  out->vsys_stat = (uint8_t)(regs[0x0B] & 1U);
  out->fault_reg = regs[0x0C];

  out->force_vindpm = (uint8_t)((regs[0x0D] >> 7) & 1U);
  out->vindpm_mv = 2600U + (uint32_t)(regs[0x0D] & 0x7FU) * 100U;

  out->vbat_mv = 2304U + (uint32_t)(regs[0x0E] & 0x7FU) * 20U;
  out->vsys_mv = 2304U + (uint32_t)(regs[0x0F] & 0x7FU) * 20U;

  out->vbus_gd = (uint8_t)((regs[0x11] >> 7) & 1U);
  out->vbus_mv = out->vbus_gd ? (2600U + (uint32_t)(regs[0x11] & 0x7FU) * 100U) : 0U;
  out->ichgr_ma = (uint32_t)(regs[0x12] & 0x7FU) * 50U;

  out->vdpm_stat = (uint8_t)((regs[0x13] >> 7) & 1U);
  out->idpm_stat = (uint8_t)((regs[0x13] >> 6) & 1U);
  out->idpm_lim_ma = 100U + (uint32_t)(regs[0x13] & 0x3FU) * 50U;
}

uint8_t Mtk6366Sc8989xEncodeIinlim(uint32_t ma) {
  if (ma < 100U) ma = 100U;
  if (ma > SC89890H_CHG_MAX_IINLIM_MA) ma = SC89890H_CHG_MAX_IINLIM_MA;
  return (uint8_t)(((ma - 100U) / 50U) & 0x3FU);
}

uint8_t Mtk6366Sc8989xEncodeIchg(uint32_t ma) {
  if (ma > SC89890H_CHG_MAX_ICHG_MA) ma = SC89890H_CHG_MAX_ICHG_MA;
  return (uint8_t)((ma / 60U) & 0x7FU);
}

uint8_t Mtk6366Sc8989xEncodeVreg(uint32_t mv) {
  if (mv < 3840U) mv = 3840U;
  if (mv > SC89890H_CHG_MAX_VREG_MV) mv = SC89890H_CHG_MAX_VREG_MV;
  return (uint8_t)((((mv - 3840U) / 16U) & 0x3FU) << 2);
}

uint8_t Mtk6366Sc8989xEncodeVindpm(uint32_t mv) {
  if (mv < SC89890H_CHG_MIN_VINDPM_MV) mv = SC89890H_CHG_MIN_VINDPM_MV;
  if (mv > 15300U) mv = 15300U;
  return (uint8_t)(0x80U | (((mv - 2600U) / 100U) & 0x7FU));
}

MTK_BAT_JEITA_ZONE Sc89890hChargerClassifyJeita(uint8_t temp_valid, int32_t temp_deci_c,
                                       uint8_t fault_reg) {
  if ((fault_reg & 0x07U) != 0U) return MTK_BAT_JEITA_HOT; /* Hardware NTC fault */
  if (!temp_valid) return MTK_BAT_JEITA_UNKNOWN;
  if (temp_deci_c < 0) return MTK_BAT_JEITA_COLD;
  if (temp_deci_c < 100) return MTK_BAT_JEITA_COOL;
  if (temp_deci_c < 450) return MTK_BAT_JEITA_NORMAL;
  if (temp_deci_c < 500) return MTK_BAT_JEITA_WARM;
  return MTK_BAT_JEITA_HOT;
}

void Sc89890hChargerComputeTarget(MTK_BAT_CHARGER_CTRL_STATE *ctrl,
                             const SC89890H_DECODED *dec,
                             uint8_t temp_valid, int32_t temp_deci_c,
                             MTK_BAT_CHARGER_POLICY_MODE mode,
                             MTK_BAT_CHARGER_TARGET *out) {
  MTK_BAT_JEITA_ZONE zone;
  uint32_t req_iinlim = 500U;
  uint32_t req_ichg = 540U;
  uint32_t req_vreg = SC89890H_CHG_MAX_VREG_MV;
  uint32_t req_vindpm = SC89890H_CHG_DEFAULT_VINDPM_MV;
  uint8_t req_chg_en = 1U;
  uint8_t req_hvdcp = 0U;
  uint8_t req_dpdm = 0U;

  if (!ctrl || !dec || !out) return;

  out->should_apply = 0U;
  out->jeita_zone = (uint8_t)MTK_BAT_JEITA_UNKNOWN;
  out->chg_enable = 0U;
  out->enable_adc_conv = 1U;
  out->enable_hvdcp = 0U;
  out->pulse_force_dpdm = 0U;
  out->iinlim_ma = 500U;
  out->ichg_ma = 540U;
  out->vreg_mv = SC89890H_CHG_JEITA_VREG_MV;
  out->vindpm_mv = SC89890H_CHG_DEFAULT_VINDPM_MV;

  if (!dec->valid || ctrl->quarantined || dec->otg_config || dec->vbus_stat == MTK_BAT_VBUS_OTG) {
    /* Fail closed: wrong chip ID, quarantined bus, or USB OTG boost active. */
    return;
  }

  zone = Sc89890hChargerClassifyJeita(temp_valid, temp_deci_c, dec->fault_reg);
  out->jeita_zone = (uint8_t)zone;

  /* Reset adaptive probe & DPDM state on VBUS disconnect or fresh reconnect. */
  if (!dec->vbus_gd) {
    ctrl->adaptive_iinlim_ma = 500U;
    ctrl->adaptive_ceiling_ma = 1500U;
    ctrl->stable_ticks = 0U;
    ctrl->dpdm_forced_this_attach = 0U;
  } else if (!ctrl->prev_vbus_gd && dec->vbus_gd) {
    ctrl->adaptive_iinlim_ma = 500U;
    ctrl->adaptive_ceiling_ma = (ctrl->typec_rp_ma >= 1500U) ? ctrl->typec_rp_ma : 1500U;
    ctrl->stable_ticks = 0U;
    ctrl->dpdm_forced_this_attach = 0U;
  }
  ctrl->prev_vbus_gd = dec->vbus_gd;

  if (mode == SC89890H_CHG_POLICY_READ_ONLY) {
    return;
  }

  if (!dec->vbus_gd) {
    /* Unplugged: keep ADC conversion active for live BATV/VSYS telemetry, reset limits safe. */
    out->should_apply = 1U;
    out->chg_enable = (zone == MTK_BAT_JEITA_COLD || zone == MTK_BAT_JEITA_HOT) ? 0U : 1U;
    out->iinlim_ma = 500U;
    out->ichg_ma = 540U;
    out->vreg_mv = (zone == MTK_BAT_JEITA_NORMAL) ? SC89890H_CHG_MAX_VREG_MV : SC89890H_CHG_JEITA_VREG_MV;
    out->vindpm_mv = SC89890H_CHG_DEFAULT_VINDPM_MV;
    return;
  }

  /* If VBUS just attached and BC1.2 hasn't classified yet (NONE or UNKNOWN), pulse FORCE_DPDM once. */
  if (!ctrl->dpdm_forced_this_attach && !ctrl->pd_contract_ok &&
      (dec->vbus_stat == MTK_BAT_VBUS_NONE || dec->vbus_stat == MTK_BAT_VBUS_UNKNOWN)) {
    req_dpdm = 1U;
    ctrl->dpdm_forced_this_attach = 1U;
  }

  switch (mode) {
    case SC89890H_CHG_POLICY_USB500:
      req_iinlim = 500U;
      req_ichg = 540U;
      break;
    case SC89890H_CHG_POLICY_AC1500:
      req_iinlim = 1500U;
      req_ichg = 1800U;
      break;
    case SC89890H_CHG_POLICY_AC2050:
      req_iinlim = 2050U;
      req_ichg = 2400U;
      break;
    case SC89890H_CHG_POLICY_AC3000:
      req_iinlim = 3000U;
      req_ichg = 3000U;
      break;
    case SC89890H_CHG_POLICY_CHARGE_OFF:
      req_iinlim = 500U;
      req_ichg = 0U;
      req_chg_en = 0U;
      break;
    case SC89890H_CHG_POLICY_AUTO:
    default:
      if (ctrl->pd_contract_ok && ctrl->pd_mv >= 8500U && dec->vbus_mv >= 7500U) {
        /* Negotiated 9V USB-PD contract (up to 18-20W): buck converts 9V*2A -> ~3A battery! */
        req_vindpm = SC89890H_CHG_PD9V_VINDPM_MV;
        req_iinlim = (ctrl->pd_ma >= 500U && ctrl->pd_ma <= 2200U) ? ctrl->pd_ma : 2000U;
        req_ichg = SC89890H_CHG_MAX_ICHG_MA;
      } else if (ctrl->pd_contract_ok && ctrl->pd_mv >= 4750U && ctrl->pd_ma >= 1000U) {
        /* Negotiated 5V USB-PD contract (e.g. 5V/2A or 5V/3A) */
        req_vindpm = SC89890H_CHG_DEFAULT_VINDPM_MV;
        req_iinlim = (ctrl->pd_ma <= SC89890H_CHG_MAX_IINLIM_MA) ? ctrl->pd_ma : SC89890H_CHG_MAX_IINLIM_MA;
        req_ichg = (req_iinlim + 400U <= SC89890H_CHG_MAX_ICHG_MA) ? (req_iinlim + 400U) : SC89890H_CHG_MAX_ICHG_MA;
      } else if (dec->vbus_stat == MTK_BAT_VBUS_HVDCP && dec->vbus_mv >= 7500U) {
        /* QC2.0 / HVDCP 9V adapter */
        req_vindpm = SC89890H_CHG_PD9V_VINDPM_MV;
        req_iinlim = 2000U;
        req_ichg = SC89890H_CHG_MAX_ICHG_MA;
        req_hvdcp = 1U;
      } else if (ctrl->typec_rp_ma >= 1500U) {
        /* AW35615 Type-C CC Rp-1.5A or Rp-3.0A hardware advertisement (handles USB-C chargers
         * with open D+/D- and high-current USB-C ports safely under VINDPM droop guard!). */
        uint32_t rp_cap = (ctrl->typec_rp_ma > SC89890H_CHG_MAX_IINLIM_MA) ? SC89890H_CHG_MAX_IINLIM_MA : ctrl->typec_rp_ma;
        if (ctrl->adaptive_ceiling_ma < rp_cap && !dec->vdpm_stat) {
          ctrl->adaptive_ceiling_ma = rp_cap;
        }
        if (ctrl->adaptive_iinlim_ma < 1000U) ctrl->adaptive_iinlim_ma = 1000U;
        if (dec->vdpm_stat || (dec->vbus_mv > 0U && dec->vbus_mv < 4550U)) {
          if (ctrl->adaptive_iinlim_ma > 500U) {
            ctrl->adaptive_iinlim_ma -= 250U;
            if (ctrl->adaptive_iinlim_ma < 500U) ctrl->adaptive_iinlim_ma = 500U;
            ctrl->adaptive_ceiling_ma = ctrl->adaptive_iinlim_ma;
          }
          ctrl->stable_ticks = 0U;
        } else if (dec->pg_stat && dec->vbus_mv >= 4600U &&
                   ctrl->adaptive_iinlim_ma < ctrl->adaptive_ceiling_ma) {
          ctrl->stable_ticks++;
          if (ctrl->stable_ticks >= 1U) {
            ctrl->adaptive_iinlim_ma += 500U;
            if (ctrl->adaptive_iinlim_ma > ctrl->adaptive_ceiling_ma) {
              ctrl->adaptive_iinlim_ma = ctrl->adaptive_ceiling_ma;
            }
            ctrl->stable_ticks = 0U;
          }
        }
        req_iinlim = ctrl->adaptive_iinlim_ma;
        req_ichg = (req_iinlim + 400U <= SC89890H_CHG_MAX_ICHG_MA) ? (req_iinlim + 400U) : SC89890H_CHG_MAX_ICHG_MA;
        if (dec->vbus_stat == MTK_BAT_VBUS_DCP) req_hvdcp = 1U;
      } else if (dec->vbus_stat == MTK_BAT_VBUS_DCP || dec->vbus_stat == MTK_BAT_VBUS_HVDCP ||
                 dec->vbus_stat == MTK_BAT_VBUS_NONSTD) {
        req_iinlim = 2050U;
        req_ichg = 2400U;
        if (dec->vbus_stat == MTK_BAT_VBUS_DCP || dec->vbus_stat == MTK_BAT_VBUS_HVDCP) {
          req_hvdcp = 1U;
        }
      } else if (dec->vbus_stat == MTK_BAT_VBUS_CDP) {
        req_iinlim = 1500U;
        req_ichg = 1800U;
      } else if (dec->vbus_stat == MTK_BAT_VBUS_SDP) {
        /* USB_SDP without Type-C Rp>=1.5A or PD contract:
         * VINDPM-guarded conservative ramp (500 -> 750 -> 1000 mA) so USB 3.0 / USB-C
         * host ports and non-BC1.2 adapters deliver ~4.5-5W safely while weak 500 mA
         * USB 2.0 ports immediately back off & lock ceiling if VBUS droops < 4550 mV. */
        if (ctrl->adaptive_iinlim_ma < 500U) ctrl->adaptive_iinlim_ma = 500U;
        if (ctrl->adaptive_ceiling_ma < 500U || ctrl->adaptive_ceiling_ma > 1000U) {
          ctrl->adaptive_ceiling_ma = 1000U;
        }
        if (dec->vdpm_stat || (dec->vbus_mv > 0U && dec->vbus_mv < 4550U)) {
          if (ctrl->adaptive_iinlim_ma > 500U) {
            ctrl->adaptive_iinlim_ma -= 250U;
            if (ctrl->adaptive_iinlim_ma < 500U) ctrl->adaptive_iinlim_ma = 500U;
            ctrl->adaptive_ceiling_ma = ctrl->adaptive_iinlim_ma;
          }
          ctrl->stable_ticks = 0U;
        } else if (dec->pg_stat && dec->vbus_mv >= 4600U &&
                   ctrl->adaptive_iinlim_ma < ctrl->adaptive_ceiling_ma) {
          ctrl->stable_ticks++;
          if (ctrl->stable_ticks >= 2U) {
            ctrl->adaptive_iinlim_ma += 250U;
            if (ctrl->adaptive_iinlim_ma > ctrl->adaptive_ceiling_ma) {
              ctrl->adaptive_iinlim_ma = ctrl->adaptive_ceiling_ma;
            }
            ctrl->stable_ticks = 0U;
          }
        }
        req_iinlim = ctrl->adaptive_iinlim_ma;
        req_ichg = (req_iinlim + 300U <= SC89890H_CHG_MAX_ICHG_MA) ? (req_iinlim + 300U) : SC89890H_CHG_MAX_ICHG_MA;
      } else {
        /* VBUS_STAT == UNKNOWN (or 0 while VBUS_GD==1):
         * VINDPM-guarded conservative ramp: steps up 500 -> 1500 mA only if VBUS >= 4650 mV
         * and VDPM_STAT == 0 for 2 consecutive ticks; backs off immediately on any droop. */
        if (ctrl->adaptive_iinlim_ma < 500U) ctrl->adaptive_iinlim_ma = 500U;
        if (ctrl->adaptive_ceiling_ma < 500U || ctrl->adaptive_ceiling_ma > 1500U) {
          ctrl->adaptive_ceiling_ma = 1500U;
        }
        if (dec->vdpm_stat || (dec->vbus_mv > 0U && dec->vbus_mv < 4600U)) {
          if (ctrl->adaptive_iinlim_ma > 500U) {
            ctrl->adaptive_iinlim_ma -= 250U;
            if (ctrl->adaptive_iinlim_ma < 500U) ctrl->adaptive_iinlim_ma = 500U;
          }
          ctrl->adaptive_ceiling_ma = ctrl->adaptive_iinlim_ma;
          ctrl->stable_ticks = 0U;
        } else if (dec->pg_stat && dec->vbus_mv >= 4650U &&
                   ctrl->adaptive_iinlim_ma < ctrl->adaptive_ceiling_ma) {
          ctrl->stable_ticks++;
          if (ctrl->stable_ticks >= 2U) {
            ctrl->adaptive_iinlim_ma += 250U;
            if (ctrl->adaptive_iinlim_ma > ctrl->adaptive_ceiling_ma) {
              ctrl->adaptive_iinlim_ma = ctrl->adaptive_ceiling_ma;
            }
            ctrl->stable_ticks = 0U;
          }
        }
        req_iinlim = ctrl->adaptive_iinlim_ma;
        req_ichg = (req_iinlim + 300U <= SC89890H_CHG_MAX_ICHG_MA) ? (req_iinlim + 300U) : SC89890H_CHG_MAX_ICHG_MA;
      }
      break;
  }

  /* Enforce JEITA thermal limits regardless of requested policy mode. */
  if (zone == MTK_BAT_JEITA_COLD || zone == MTK_BAT_JEITA_HOT) {
    req_chg_en = 0U;
    req_ichg = 0U;
    req_vreg = SC89890H_CHG_JEITA_VREG_MV;
  } else if (zone == MTK_BAT_JEITA_COOL || zone == MTK_BAT_JEITA_WARM || zone == MTK_BAT_JEITA_UNKNOWN) {
    if (req_ichg > SC89890H_CHG_JEITA_ICHG_MA) req_ichg = SC89890H_CHG_JEITA_ICHG_MA;
    req_vreg = SC89890H_CHG_JEITA_VREG_MV;
  }

  /* Hardware safety caps. */
  if (req_iinlim > SC89890H_CHG_MAX_IINLIM_MA) req_iinlim = SC89890H_CHG_MAX_IINLIM_MA;
  if (req_ichg > SC89890H_CHG_MAX_ICHG_MA) req_ichg = SC89890H_CHG_MAX_ICHG_MA;
  if (req_vreg > SC89890H_CHG_MAX_VREG_MV) req_vreg = SC89890H_CHG_MAX_VREG_MV;

  /* Hardware fault check: disable charging if BATOVP (bit 3) or CHRG_FAULT thermal/timer. */
  if ((dec->fault_reg & 0x08U) != 0U || ((dec->fault_reg >> 4) & 0x03U) >= 2U) {
    req_chg_en = 0U;
  }

  out->should_apply = 1U;
  out->chg_enable = req_chg_en;
  out->enable_hvdcp = req_hvdcp;
  out->pulse_force_dpdm = req_dpdm;
  out->iinlim_ma = req_iinlim;
  out->ichg_ma = req_ichg;
  out->vreg_mv = req_vreg;
  out->vindpm_mv = req_vindpm;
}

int Sc89890hChargerReadAll(const SC89890H_REG_IO *io, SC89890H_DECODED *out) {
  uint8_t regs[SC89890H_REG_COUNT];
  uint8_t r;
  if (!io || !io->read_reg || !out) return 0;
  for (r = 0U; r < SC89890H_REG_COUNT; ++r) {
    if (!io->read_reg(io->ctx, r, &regs[r])) {
      out->valid = 0U;
      return 0;
    }
  }
  Mtk6366Sc8989xDecodeSnapshot(regs, out);
  return out->valid ? 1 : 0;
}

static int WriteIfChanged(const SC89890H_REG_IO *io, MTK_BAT_CHARGER_CTRL_STATE *ctrl,
                          uint8_t reg, uint8_t cur_val, uint8_t new_val) {
  if (cur_val == new_val) return 1;
  if (!io->write_reg(io->ctx, reg, new_val)) {
    ctrl->error_count++;
    ctrl->quarantined = 1U;
    return 0;
  }
  ctrl->write_count++;
  return 1;
}

int Sc89890hChargerApplyTarget(const SC89890H_REG_IO *io,
                          MTK_BAT_CHARGER_CTRL_STATE *ctrl,
                          const SC89890H_DECODED *cur,
                          const MTK_BAT_CHARGER_TARGET *target) {
  uint8_t reg00, reg02, reg03, reg04, reg06, reg07, reg0d;
  if (!io || !io->read_reg || !io->write_reg || !ctrl || !cur || !target) return 0;
  if (!target->should_apply) return 1;
  if (!cur->valid || ctrl->quarantined || cur->otg_config) return 0;

  /* 1. Disable charger watchdog timer (REG07[5:4]=00) matching stock sc8989x_charger_probe. */
  reg07 = (uint8_t)(cur->raw[0x07] & ~0x30U);
  if (!WriteIfChanged(io, ctrl, 0x07U, cur->raw[0x07], reg07)) return 0;

  /* 2. Enable continuous 1s ADC conversion (REG02[7:6]) + AUTO_DPDM (bit 0);
   * enable HVDCP (bit 3) only on DCP/HVDCP, and pulse FORCE_DPDM (bit 1) on fresh unknown attach. */
  reg02 = (uint8_t)((cur->raw[0x02] & ~0x1AU) |
                    (target->enable_adc_conv ? 0xC1U : 0x01U) |
                    (target->enable_hvdcp ? 0x08U : 0x00U) |
                    (target->pulse_force_dpdm ? 0x02U : 0x00U));
  if (!WriteIfChanged(io, ctrl, 0x02U, cur->raw[0x02], reg02)) return 0;

  /* 3. Set absolute VINDPM (REG0D) BEFORE raising IINLIM so weak sources never brown out. */
  reg0d = Mtk6366Sc8989xEncodeVindpm(target->vindpm_mv);
  if (!WriteIfChanged(io, ctrl, 0x0DU, cur->raw[0x0D], reg0d)) return 0;

  /* 4. Set CV charge voltage limit (REG06[7:2]), preserving BATLOWV & VRECHG bits [1:0]. */
  reg06 = (uint8_t)((cur->raw[0x06] & 0x03U) | Mtk6366Sc8989xEncodeVreg(target->vreg_mv));
  if (!WriteIfChanged(io, ctrl, 0x06U, cur->raw[0x06], reg06)) return 0;

  /* 5. Set fast-charge current (REG04[6:0]), preserving bit 7 = 0 (EN_PUMPX=0). */
  reg04 = Mtk6366Sc8989xEncodeIchg(target->ichg_ma);
  if (!WriteIfChanged(io, ctrl, 0x04U, cur->raw[0x04], reg04)) return 0;

  /* 6. Set IINLIM (REG00[5:0]), clear EN_HIZ (bit 7) and EN_ILIM (bit 6). */
  reg00 = Mtk6366Sc8989xEncodeIinlim(target->iinlim_ma);
  if (!WriteIfChanged(io, ctrl, 0x00U, cur->raw[0x00], reg00)) return 0;

  /* 7. Set CHG_CONFIG (REG03 bit 4), NEVER touching OTG_CONFIG (bit 5 = 0) or WD_RST (bit 6 = 0). */
  reg03 = (uint8_t)((cur->raw[0x03] & ~0x70U) | (target->chg_enable ? 0x10U : 0x00U));
  if (!WriteIfChanged(io, ctrl, 0x03U, cur->raw[0x03], reg03)) return 0;

  return 1;
}
