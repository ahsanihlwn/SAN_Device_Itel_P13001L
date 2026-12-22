/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkTypecPd.h"

/* AW35615 / FUSB302B register offsets (verified in shipped aw35615_whole.ko) */
enum {
  AW_REG_DEVICE_ID   = 0x01U,
  AW_REG_SWITCHES0   = 0x02U,
  AW_REG_SWITCHES1   = 0x03U,
  AW_REG_MEASURE     = 0x04U,
  AW_REG_CONTROL0    = 0x06U,
  AW_REG_CONTROL1    = 0x07U,
  AW_REG_CONTROL2    = 0x08U,
  AW_REG_CONTROL3    = 0x09U,
  AW_REG_POWER       = 0x0BU,
  AW_REG_RESET       = 0x0CU,
  AW_REG_INTERRUPTA  = 0x3EU,
  AW_REG_INTERRUPTB  = 0x3FU,
  AW_REG_STATUS0     = 0x40U,
  AW_REG_STATUS1     = 0x41U,
  AW_REG_INTERRUPT   = 0x42U,
  AW_REG_FIFOS       = 0x43U
};

/* FUSB302B / AW35615 TX FIFO tokens */
enum {
  AW_TOK_SOP1    = 0x12U,
  AW_TOK_SOP2    = 0x13U,
  AW_TOK_EOP     = 0x14U,
  AW_TOK_PACKSYM = 0x80U,
  AW_TOK_TXON    = 0xA1U,
  AW_TOK_TXOFF   = 0xFEU,
  AW_TOK_JAMCRC  = 0xFFU
};

/* USB-PD Control & Data Message Types */
enum {
  PD_CTRL_GOODCRC        = 0x01U,
  PD_CTRL_ACCEPT         = 0x03U,
  PD_CTRL_REJECT         = 0x04U,
  PD_CTRL_PS_RDY         = 0x06U,
  PD_CTRL_GET_SOURCE_CAP = 0x07U,
  PD_DATA_SOURCE_CAP     = 0x01U,
  PD_DATA_REQUEST        = 0x02U
};

static int AwR1(const AW35615_IO *io, uint8_t reg, uint8_t *val) {
  return (io && io->read_bytes && val) ? io->read_bytes(io->ctx, reg, val, 1U) : 0;
}

static int AwW1(const AW35615_IO *io, uint8_t reg, uint8_t val) {
  return (io && io->write_bytes) ? io->write_bytes(io->ctx, reg, &val, 1U) : 0;
}

void Aw35615TypecPdResetState(AW35615_TYPEC_PD_STATE *st) {
  uint32_t i;
  if (!st) return;
  st->cc1_bc_lvl = 0U;
  st->cc2_bc_lvl = 0U;
  st->active_cc = 0U;
  st->vbus_ok = 0U;
  st->rp_ma = 0U;
  st->pd_attempted = 0U;
  st->pd_contract_ok = 0U;
  st->pd_pdo_count = 0U;
  st->pd_selected_idx = 0U;
  st->pd_mv = 0U;
  st->pd_ma = 0U;
  st->pd_msg_id = 0U;
  for (i = 0U; i < AW35615_MAX_PDOS; ++i) st->pd_src_pdos[i] = 0U;
}

uint32_t Mtk6366PdSelectFixedPdo(const uint32_t *pdos, uint32_t count,
                             uint32_t max_mv,
                             uint8_t *out_obj_pos,
                             uint16_t *out_mv,
                             uint16_t *out_ma) {
  uint32_t i;
  uint32_t best_score = 0U;
  uint8_t best_pos = 0U;
  uint16_t best_mv = 0U;
  uint16_t best_ma = 0U;

  if (!pdos || count == 0U || !out_obj_pos || !out_mv || !out_ma) return 0U;
  if (count > AW35615_MAX_PDOS) count = AW35615_MAX_PDOS;
  if (max_mv > MTK_BAT_PD_MAX_SAFE_MV) max_mv = MTK_BAT_PD_MAX_SAFE_MV;

  for (i = 0U; i < count; ++i) {
    uint32_t pdo = pdos[i];
    uint32_t ptype = (pdo >> 30) & 0x03U;
    uint32_t mv, ma, safe_ma, score;

    if (ptype != 0U) continue; /* Fixed Supply PDO only */
    mv = ((pdo >> 10) & 0x3FFU) * 50U;
    ma = (pdo & 0x3FFU) * 10U;
    if (mv < 4750U || mv > max_mv || ma < 500U) continue;

    safe_ma = (mv >= 8500U) ? MTK_BAT_PD_MAX_SAFE_MA_9V : MTK_BAT_PD_MAX_SAFE_MA_5V;
    if (ma > safe_ma) ma = safe_ma;

    /* Power score in mW, slight tie-break preference for higher voltage (lower cable loss) */
    score = (mv * ma) / 1000U + (mv / 100U);
    if (score > best_score) {
      best_score = score;
      best_pos = (uint8_t)(i + 1U);
      best_mv = (uint16_t)mv;
      best_ma = (uint16_t)ma;
    }
  }

  *out_obj_pos = best_pos;
  *out_mv = best_mv;
  *out_ma = best_ma;
  return (best_pos != 0U) ? 1U : 0U;
}

uint32_t Mtk6366PdBuildFixedRdo(uint8_t obj_pos, uint16_t op_ma, uint16_t max_ma) {
  uint32_t op10 = ((uint32_t)op_ma / 10U) & 0x3FFU;
  uint32_t max10 = ((uint32_t)max_ma / 10U) & 0x3FFU;
  return (((uint32_t)(obj_pos & 0x07U)) << 28) |
         (1U << 24) | /* No USB Suspend */
         (op10 << 10) |
         max10;
}

static uint16_t BcLvlToMa(uint8_t bc_lvl) {
  switch (bc_lvl & 0x03U) {
    case 3U: return 3000U;
    case 2U: return 1500U;
    case 1U: return 500U;
    default: return 0U;
  }
}

int Aw35615TypecPdProbeAndSenseCc(const AW35615_IO *io, AW35615_TYPEC_PD_STATE *st) {
  uint8_t dev_id = 0U, s0_cc1 = 0U, s0_cc2 = 0U;
  uint8_t sw0_save = 0U, pwr_save = 0U;
  uint8_t cc1_bc, cc2_bc;

  if (!io || !st || !io->read_bytes || !io->write_bytes || !io->delay_us) return 0;

  if (!AwR1(io, AW_REG_DEVICE_ID, &dev_id)) return 0;
  if (dev_id == 0x00U || dev_id == 0xFFU) return 0;
  st->detected = 1U;
  st->device_id = dev_id;

  /* If a 9V PD contract is already active on a known CC pin, just sample STATUS0
   * on the active CC without disturbing SWITCHES0/POWER or BMC RX! */
  if (st->pd_contract_ok && (st->active_cc == 1U || st->active_cc == 2U)) {
    uint8_t s0 = 0U;
    if (!AwR1(io, AW_REG_STATUS0, &s0)) return 0;
    st->vbus_ok = (uint8_t)((s0 >> 7) & 1U);
    if (st->active_cc == 1U) {
      st->cc1_bc_lvl = (uint8_t)(s0 & 0x03U);
      st->rp_ma = BcLvlToMa(st->cc1_bc_lvl);
    } else {
      st->cc2_bc_lvl = (uint8_t)(s0 & 0x03U);
      st->rp_ma = BcLvlToMa(st->cc2_bc_lvl);
    }
    return 1;
  }

  if (!AwR1(io, AW_REG_POWER, &pwr_save) || !AwR1(io, AW_REG_SWITCHES0, &sw0_save)) return 0;

  /* Hold both Sink Rd pull-downs (PDWN1|PDWN2 = 0x03) while measuring CC1 then CC2. */
  if (!AwW1(io, AW_REG_POWER, (uint8_t)(pwr_save | 0x07U))) return 0;
  if (!AwW1(io, AW_REG_SWITCHES0, 0x07U)) return 0; /* PDWN1|PDWN2|MEAS_CC1 */
  io->delay_us(io->ctx, 300U);
  if (!AwR1(io, AW_REG_STATUS0, &s0_cc1)) return 0;

  if (!AwW1(io, AW_REG_SWITCHES0, 0x0BU)) return 0; /* PDWN1|PDWN2|MEAS_CC2 */
  io->delay_us(io->ctx, 300U);
  if (!AwR1(io, AW_REG_STATUS0, &s0_cc2)) return 0;

  cc1_bc = (uint8_t)(s0_cc1 & 0x03U);
  cc2_bc = (uint8_t)(s0_cc2 & 0x03U);
  st->cc1_bc_lvl = cc1_bc;
  st->cc2_bc_lvl = cc2_bc;
  st->vbus_ok = (uint8_t)(((s0_cc1 | s0_cc2) >> 7) & 1U);

  if (cc1_bc >= cc2_bc && cc1_bc > 0U) {
    st->active_cc = 1U;
    st->rp_ma = BcLvlToMa(cc1_bc);
    (void)AwW1(io, AW_REG_SWITCHES0, 0x07U);
  } else if (cc2_bc > cc1_bc) {
    st->active_cc = 2U;
    st->rp_ma = BcLvlToMa(cc2_bc);
    (void)AwW1(io, AW_REG_SWITCHES0, 0x0BU);
  } else {
    st->active_cc = 0U;
    st->rp_ma = 0U;
    (void)AwW1(io, AW_REG_SWITCHES0, 0x03U);
  }
  return 1;
}

static int AwTxPdMsg(const AW35615_IO *io, uint16_t hdr,
                     const uint32_t *objs, uint8_t num_objs) {
  uint8_t pkt[48];
  uint32_t n = 0U, i;
  uint8_t payload_bytes = (uint8_t)(2U + num_objs * 4U);

  pkt[n++] = AW_TOK_SOP1;
  pkt[n++] = AW_TOK_SOP1;
  pkt[n++] = AW_TOK_SOP1;
  pkt[n++] = AW_TOK_SOP2;
  pkt[n++] = (uint8_t)(AW_TOK_PACKSYM | (payload_bytes & 0x1FU));
  pkt[n++] = (uint8_t)(hdr & 0xFFU);
  pkt[n++] = (uint8_t)((hdr >> 8) & 0xFFU);
  for (i = 0U; i < num_objs; ++i) {
    pkt[n++] = (uint8_t)(objs[i] & 0xFFU);
    pkt[n++] = (uint8_t)((objs[i] >> 8) & 0xFFU);
    pkt[n++] = (uint8_t)((objs[i] >> 16) & 0xFFU);
    pkt[n++] = (uint8_t)((objs[i] >> 24) & 0xFFU);
  }
  pkt[n++] = AW_TOK_JAMCRC;
  pkt[n++] = AW_TOK_EOP;
  pkt[n++] = AW_TOK_TXOFF;
  pkt[n++] = AW_TOK_TXON;

  return io->write_bytes(io->ctx, AW_REG_FIFOS, pkt, n);
}

static int AwRxPdMsg(const AW35615_IO *io, uint16_t *out_hdr,
                     uint32_t out_objs[AW35615_MAX_PDOS], uint8_t *out_num_objs) {
  uint8_t s1 = 0U, tok = 0U, hbuf[2], crc[4];
  uint16_t hdr;
  uint8_t num_objs, i;

  if (!AwR1(io, AW_REG_STATUS1, &s1)) return 0;
  if ((s1 & 0x20U) != 0U) return 0; /* RX_EMPTY == 1 */

  if (!AwR1(io, AW_REG_FIFOS, &tok)) return 0;
  if (!io->read_bytes(io->ctx, AW_REG_FIFOS, hbuf, 2U)) return 0;
  hdr = (uint16_t)hbuf[0] | ((uint16_t)hbuf[1] << 8);
  num_objs = (uint8_t)((hdr >> 12) & 0x07U);

  for (i = 0U; i < num_objs; ++i) {
    uint8_t ob[4];
    if (!io->read_bytes(io->ctx, AW_REG_FIFOS, ob, 4U)) return 0;
    if (i < AW35615_MAX_PDOS) {
      out_objs[i] = (uint32_t)ob[0] | ((uint32_t)ob[1] << 8) |
                    ((uint32_t)ob[2] << 16) | ((uint32_t)ob[3] << 24);
    }
  }
  (void)io->read_bytes(io->ctx, AW_REG_FIFOS, crc, 4U);

  /* Only accept SOP packets (top 3 bits == 111b = 0xE0) */
  if ((tok & 0xE0U) != 0xE0U) return 0;
  *out_hdr = hdr;
  *out_num_objs = num_objs;
  return 1;
}

static uint16_t BuildSinkPdHdr(uint8_t msg_type, uint8_t num_objs, uint8_t msg_id) {
  /* SpecRev=01 (PD 2.0), PowerRole=0 (Sink), DataRole=0 (UFP), Extended=0 */
  return (uint16_t)((msg_type & 0x1FU) |
                    (1U << 6) |
                    (((uint16_t)(msg_id & 0x07U)) << 9) |
                    (((uint16_t)(num_objs & 0x07U)) << 12));
}

int Aw35615TypecPdTryNegotiateSink(const AW35615_IO *io, AW35615_TYPEC_PD_STATE *st) {
  uint8_t sw0, sw1, dummy;
  uint32_t objs[AW35615_MAX_PDOS];
  uint16_t hdr = 0U;
  uint8_t num_objs = 0U;
  uint32_t ms;
  int got_caps = 0, got_accept = 0, got_psrdy = 0;

  if (!io || !st || !st->detected || (st->active_cc != 1U && st->active_cc != 2U)) return 0;
  st->pd_attempted = 1U;
  st->pd_contract_ok = 0U;
  st->pd_pdo_count = 0U;
  st->pd_selected_idx = 0U;
  st->pd_mv = 0U;
  st->pd_ma = 0U;

  sw0 = (st->active_cc == 1U) ? 0x07U : 0x0BU; /* PDWN1|PDWN2|MEAS_CCx */
  sw1 = (uint8_t)(((st->active_cc == 1U) ? 0x01U : 0x02U) | 0x04U | 0x20U); /* TXCCx|AUTO_CRC|REV2 */

  /* Reset PD logic only (0x02), power internal osc (0x0F), arm AUTO_CRC + AUTO_RETRY */
  if (!AwW1(io, AW_REG_RESET, 0x02U)) return 0;
  if (!AwW1(io, AW_REG_POWER, 0x0FU)) return 0;
  if (!AwW1(io, AW_REG_CONTROL2, 0x00U)) return 0;
  if (!AwW1(io, AW_REG_SWITCHES0, sw0)) return 0;
  if (!AwW1(io, AW_REG_SWITCHES1, sw1)) return 0;
  if (!AwW1(io, AW_REG_CONTROL3, 0x07U)) return 0; /* AUTO_RETRY + 3 retries */
  if (!AwW1(io, AW_REG_CONTROL0, 0x40U)) return 0; /* TX_FLUSH */
  if (!AwW1(io, AW_REG_CONTROL1, 0x04U)) return 0; /* RX_FLUSH */
  (void)AwR1(io, AW_REG_INTERRUPTA, &dummy);
  (void)AwR1(io, AW_REG_INTERRUPTB, &dummy);
  (void)AwR1(io, AW_REG_INTERRUPT, &dummy);

  /* Proactively ask PD source for Source_Capabilities (works even if already attached pre-OS) */
  (void)AwTxPdMsg(io, BuildSinkPdHdr(PD_CTRL_GET_SOURCE_CAP, 0U, st->pd_msg_id), 0, 0U);
  st->pd_msg_id = (uint8_t)((st->pd_msg_id + 1U) & 0x07U);

  /* Poll up to 220 ms for Source_Capabilities */
  for (ms = 0U; ms < 110U; ++ms) {
    if (AwRxPdMsg(io, &hdr, objs, &num_objs)) {
      uint8_t mtype = (uint8_t)(hdr & 0x1FU);
      if (num_objs > 0U && mtype == PD_DATA_SOURCE_CAP) {
        uint8_t i;
        st->pd_pdo_count = (num_objs > AW35615_MAX_PDOS) ? AW35615_MAX_PDOS : num_objs;
        for (i = 0U; i < st->pd_pdo_count; ++i) st->pd_src_pdos[i] = objs[i];
        got_caps = 1;
        break;
      }
    }
    io->delay_us(io->ctx, 2000U);
  }

  if (!got_caps) {
    /* Non-PD port (PC USB or plain 5V adapter): leave clean Sink Rd + POWER=0x07 */
    (void)AwW1(io, AW_REG_SWITCHES1, 0x00U);
    (void)AwW1(io, AW_REG_POWER, 0x07U);
    return 0;
  }

  {
    uint8_t best_pos = 0U;
    uint16_t best_mv = 0U, best_ma = 0U;
    uint32_t rdo;
    if (!Mtk6366PdSelectFixedPdo(st->pd_src_pdos, st->pd_pdo_count, MTK_BAT_PD_MAX_SAFE_MV,
                             &best_pos, &best_mv, &best_ma)) {
      (void)AwW1(io, AW_REG_POWER, 0x07U);
      return 0;
    }

    rdo = Mtk6366PdBuildFixedRdo(best_pos, best_ma, best_ma);
    if (!AwTxPdMsg(io, BuildSinkPdHdr(PD_DATA_REQUEST, 1U, st->pd_msg_id), &rdo, 1U)) {
      return 0;
    }
    st->pd_msg_id = (uint8_t)((st->pd_msg_id + 1U) & 0x07U);

    /* Wait up to 600 ms for Accept + PS_RDY */
    for (ms = 0U; ms < 300U; ++ms) {
      if (AwRxPdMsg(io, &hdr, objs, &num_objs)) {
        uint8_t mtype = (uint8_t)(hdr & 0x1FU);
        if (num_objs == 0U) {
          if (mtype == PD_CTRL_ACCEPT) {
            got_accept = 1;
          } else if (mtype == PD_CTRL_PS_RDY && got_accept) {
            got_psrdy = 1;
            break;
          } else if (mtype == PD_CTRL_REJECT) {
            break;
          }
        }
      }
      io->delay_us(io->ctx, 2000U);
    }

    if (got_accept && got_psrdy) {
      st->pd_contract_ok = 1U;
      st->pd_selected_idx = best_pos;
      st->pd_mv = best_mv;
      st->pd_ma = best_ma;
      return 1;
    }
  }

  (void)AwW1(io, AW_REG_SWITCHES1, 0x00U);
  (void)AwW1(io, AW_REG_POWER, 0x07U);
  return 0;
}
