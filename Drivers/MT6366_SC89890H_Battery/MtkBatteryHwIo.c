/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkBatteryHwIo.h"
#include "BatteryAdcCore.h"
#include "BatteryCoulombCore.h"
#include "BatteryGaugeCore.h"
#include "BatterySnapshotIo.h"

/* MT6789 PWRAP SWINF2 offsets (verified from shipped mtk-pmic-wrap.ko) */
enum {
  PWRAP_SWINF2_CMD    = 0x880U,
  PWRAP_SWINF2_WDATA  = 0x884U,
  PWRAP_SWINF2_RDATA  = 0x894U,
  PWRAP_SWINF2_VLDCLR = 0x8A4U,
  PWRAP_SWINF2_STATUS = 0x8A8U,
  PWRAP_FSM_IDLE      = 0U,
  PWRAP_FSM_WFVLDCLR  = 6U,
  PWRAP_CMD_WRITE_BIT = 0x20000000U,
  PWRAP_MAX_POLLS     = 1000U
};

/* MT6358/MT6366 PMIC offsets (verified from mt635x-auxadc.c & mt6358_battery.ko) */
enum {
  PMIC_RTC_AL_MTH       = 0x05AAU,
  PMIC_FG_INFO_CON0     = 0x0D9AU,
  PMIC_AUXADC_RQST0     = 0x1108U,
  PMIC_AUXADC_ADC3      = 0x108EU,
  PMIC_AUXADC_RDY_BIT   = 0x8000U,
  PMIC_AUXADC_12B_MASK  = 0x0FFFU,
  PMIC_AUXADC_BATTEMP_BIT = 0x0008U,
  PMIC_BATTEMP_POLLS    = 200U
};

/* MT6983-compatible I2C5 offsets (verified native on MT6789 SAN I 020/029/030) */
enum {
  I2C_DATA         = 0x00U,
  I2C_IRQ_MASK     = 0x08U,
  I2C_IRQ_STATUS   = 0x0CU,
  I2C_CONTROL      = 0x10U,
  I2C_WRITE_LEN    = 0x14U,
  I2C_TRANSACTIONS = 0x18U,
  I2C_START        = 0x24U,
  I2C_FIFO_CLEAR   = 0x38U,
  I2C_READ_LEN     = 0x44U,
  I2C_SLAVE_ADDR1  = 0x94U,
  I2C_FIFO_STAT    = 0xF4U,
  I2C_DONE         = 0x01U,
  I2C_ERROR        = 0x0EU,
  I2C_IRQ_BITS     = 0x0FU,
  I2C_DIR_RESTART  = 0x12U,
  I2C_CTRL_XFER    = 0x316U,
  I2C_SC8989X_ADDR = 0xD4U, /* 7-bit 0x6A << 1 */
  I2C_AW35615_ADDR = 0x44U, /* 7-bit 0x22 << 1 */
  I2C_MAX_POLLS    = 2000U
};

static int PwrapWaitFsm(MT6366_PWRAP_DEV *dev, uint32_t expected) {
  uint32_t i;
  for (i = 0U; i < PWRAP_MAX_POLLS; ++i) {
    uint32_t sta = dev->ops.read32(dev->ops.ctx, PWRAP_SWINF2_STATUS);
    if (sta == 0xFFFFFFFFU) return 0;
    if (((sta >> 1) & 7U) == expected) return 1;
    dev->ops.stall_us(dev->ops.ctx, 10U);
  }
  /* Recover stale WFVLDCLR if waiting for idle, matching shipped pwrap_read16. */
  if (expected == PWRAP_FSM_IDLE) {
    uint32_t sta = dev->ops.read32(dev->ops.ctx, PWRAP_SWINF2_STATUS);
    if (sta != 0xFFFFFFFFU && (((sta >> 1) & 7U) == PWRAP_FSM_WFVLDCLR)) {
      dev->ops.write32(dev->ops.ctx, PWRAP_SWINF2_VLDCLR, 1U);
    }
  }
  return 0;
}

void Mt6366PwrapInit(MT6366_PWRAP_DEV *dev, const MTK_BAT_MMIO_OPS *ops) {
  if (!dev || !ops) return;
  dev->ops = *ops;
  dev->faulted = 0U;
  dev->tx_count = 0U;
  dev->err_count = 0U;
}

int Mt6366PwrapRead16(MT6366_PWRAP_DEV *dev, uint16_t pmic_reg, uint16_t *out) {
  uint32_t data;
  if (!dev || !out || !dev->ops.read32 || !dev->ops.write32 || !dev->ops.stall_us) return 0;
  if (dev->faulted) return 0;
  if (!PwrapWaitFsm(dev, PWRAP_FSM_IDLE)) {
    dev->err_count++;
    dev->faulted = 1U;
    return 0;
  }
  dev->ops.write32(dev->ops.ctx, PWRAP_SWINF2_CMD, (uint32_t)pmic_reg);
  if (!PwrapWaitFsm(dev, PWRAP_FSM_WFVLDCLR)) {
    dev->err_count++;
    dev->faulted = 1U;
    return 0;
  }
  data = dev->ops.read32(dev->ops.ctx, PWRAP_SWINF2_RDATA);
  dev->ops.write32(dev->ops.ctx, PWRAP_SWINF2_VLDCLR, 1U);
  if (data == 0xFFFFFFFFU || !PwrapWaitFsm(dev, PWRAP_FSM_IDLE)) {
    dev->err_count++;
    dev->faulted = 1U;
    return 0;
  }
  *out = (uint16_t)(data & 0xFFFFU);
  dev->tx_count++;
  return 1;
}

int Mt6366PwrapWrite16(MT6366_PWRAP_DEV *dev, uint16_t pmic_reg, uint16_t value) {
  if (!dev || !dev->ops.read32 || !dev->ops.write32 || !dev->ops.stall_us) return 0;
  if (dev->faulted) return 0;
  if (!PwrapWaitFsm(dev, PWRAP_FSM_IDLE)) {
    dev->err_count++;
    dev->faulted = 1U;
    return 0;
  }
  dev->ops.write32(dev->ops.ctx, PWRAP_SWINF2_WDATA, (uint32_t)value);
  dev->ops.write32(dev->ops.ctx, PWRAP_SWINF2_CMD, (uint32_t)pmic_reg | PWRAP_CMD_WRITE_BIT);
  if (!PwrapWaitFsm(dev, PWRAP_FSM_IDLE)) {
    dev->err_count++;
    dev->faulted = 1U;
    return 0;
  }
  dev->tx_count++;
  return 1;
}

/* Adapters matching existing verified BatteryAdcCore / BatterySnapshotIo callback signature */
static int AdcReadAdapter(void *ctx, MT6366_ADC_U16 reg, MT6366_ADC_U16 *val) {
  return Mt6366PwrapRead16((MT6366_PWRAP_DEV *)ctx, reg, val) ? 0 : -1;
}

static int AdcWriteAdapter(void *ctx, MT6366_ADC_U16 reg, MT6366_ADC_U16 val) {
  return Mt6366PwrapWrite16((MT6366_PWRAP_DEV *)ctx, reg, val) ? 0 : -1;
}

static void AdcDelayAdapter(void *ctx, MT6366_ADC_U32 us) {
  MT6366_PWRAP_DEV *dev = (MT6366_PWRAP_DEV *)ctx;
  if (dev && dev->ops.stall_us) dev->ops.stall_us(dev->ops.ctx, us);
}

int Mt6366PmicReadBatAdc(MT6366_PWRAP_DEV *dev, uint16_t *raw_out, uint32_t *mv_out) {
  MT6366_ADC_IO io;
  if (!dev || !raw_out || !mv_out) return 0;
  io.context = dev;
  io.read = AdcReadAdapter;
  io.write = AdcWriteAdapter;
  io.delay = AdcDelayAdapter;
  return Mtk6366BatteryAdcMeasure(&io, raw_out, mv_out) == MT6366_ADC_OK ? 1 : 0;
}

int Mt6366PmicReadBatTempAdc(MT6366_PWRAP_DEV *dev, uint16_t *raw_out, uint32_t *mv_out) {
  uint16_t val = 0U;
  uint32_t i, sample;
  if (!dev || !raw_out || !mv_out) return 0;
  if (!Mt6366PwrapWrite16(dev, PMIC_AUXADC_RQST0, PMIC_AUXADC_BATTEMP_BIT)) return 0;
  dev->ops.stall_us(dev->ops.ctx, 200U);
  for (i = 0U; i < PMIC_BATTEMP_POLLS; ++i) {
    if (!Mt6366PwrapRead16(dev, PMIC_AUXADC_ADC3, &val)) return 0;
    if (val & PMIC_AUXADC_RDY_BIT) {
      sample = (uint32_t)(val & PMIC_AUXADC_12B_MASK);
      *raw_out = (uint16_t)sample;
      /* 0.dts bat_temp resistance-ratio = <2 1>, 12-bit, VOLT_FULL = 1800 mV */
      *mv_out = (sample * 2U * 1800U) >> 12;
      return 1;
    }
    if (i + 1U < PMIC_BATTEMP_POLLS) dev->ops.stall_us(dev->ops.ctx, 100U);
  }
  return 0;
}

int Mt6366PmicReadGaugeSnapshot(MT6366_PWRAP_DEV *dev, uint32_t r_fg, uint32_t tune,
                             uint16_t *cur_raw_out, uint16_t *car_lo_out, uint16_t *car_hi_out,
                             int32_t *ibat_ma_x10_out, int32_t *car_units_out) {
  MT6366_ADC_IO io;
  MT6366_GAUGE_SNAPSHOT snap;
  int32_t ibat = 0, car = 0;
  int rc;
  if (!dev || !ibat_ma_x10_out || !car_units_out) return 0;
  io.context = dev;
  io.read = AdcReadAdapter;
  io.write = AdcWriteAdapter;
  io.delay = AdcDelayAdapter;
  rc = Mt6366GaugeReadSnapshotLatched(&io, &snap);
  if (rc != MTK_BAT_GIO_OK) {
    if (rc == MTK_BAT_GIO_UNSAFE) dev->faulted = 1U;
    return 0;
  }
  if (Mt6366GaugeDecodeCurrent(snap.current, r_fg, tune, &ibat) != MT6366_GAUGE_OK) return 0;
  if (Mt6366GaugeDecodeCoulomb(snap.car_low, snap.car_high, r_fg, tune, &car) != MT6366_GAUGE_OK) return 0;
  if (cur_raw_out) *cur_raw_out = snap.current;
  if (car_lo_out) *car_lo_out = snap.car_low;
  if (car_hi_out) *car_hi_out = snap.car_high;
  *ibat_ma_x10_out = ibat;
  *car_units_out = car;
  return 1;
}

int Mt6366PmicReadStoredSoc(MT6366_PWRAP_DEV *dev, uint8_t *rtc_soc_out, uint8_t *con0_soc_out) {
  uint16_t rtc_raw = 0U, con0_raw = 0U;
  uint8_t rtc_val, con0_val;
  if (!dev || !rtc_soc_out || !con0_soc_out) return 0;
  if (!Mt6366PwrapRead16(dev, PMIC_RTC_AL_MTH, &rtc_raw)) return 0;
  if (!Mt6366PwrapRead16(dev, PMIC_FG_INFO_CON0, &con0_raw)) return 0;
  /* Verified against stock rtc_ui_soc_get: returns (high_byte & 0x7F) without bit-7 gate. */
  rtc_val = (uint8_t)((rtc_raw >> 8) & 0x7FU);
  con0_val = (uint8_t)(con0_raw & 0x7FU);
  *rtc_soc_out = (rtc_val <= 100U) ? rtc_val : 0xFFU;
  *con0_soc_out = (con0_val <= 100U) ? con0_val : 0xFFU;
  return 1;
}

int Mt6366PmicSampleBattery(MT6366_PWRAP_DEV *dev, uint32_t r_fg, uint32_t tune,
                         MT6366_PMIC_BAT_READOUT *out) {
  if (!dev || !out) return 0;
  out->vbat_mv = 0U;
  out->vbat_raw = 0U;
  out->bat_temp_mv = 0U;
  out->bat_temp_raw = 0U;
  out->ibat_ma_x10 = 0;
  out->car_units = 0;
  out->fg_cur_raw = 0U;
  out->fg_car_low = 0U;
  out->fg_car_high = 0U;
  out->rtc_soc_pct = 0xFFU;
  out->con0_soc_pct = 0xFFU;
  out->vbat_valid = 0U;
  out->temp_mv_valid = 0U;
  out->gauge_valid = 0U;
  out->rtc_valid = 0U;

  if (Mt6366PmicReadBatAdc(dev, &out->vbat_raw, &out->vbat_mv)) {
    out->vbat_valid = 1U;
  }
  if (!dev->faulted && Mt6366PmicReadBatTempAdc(dev, &out->bat_temp_raw, &out->bat_temp_mv)) {
    out->temp_mv_valid = 1U;
  }
  if (!dev->faulted && Mt6366PmicReadGaugeSnapshot(dev, r_fg, tune, &out->fg_cur_raw,
                                                &out->fg_car_low, &out->fg_car_high,
                                                &out->ibat_ma_x10, &out->car_units)) {
    out->gauge_valid = 1U;
  }
  if (!dev->faulted && Mt6366PmicReadStoredSoc(dev, &out->rtc_soc_pct, &out->con0_soc_pct)) {
    out->rtc_valid = 1U;
  }
  return (out->vbat_valid || out->gauge_valid) ? 1 : 0;
}

/* ==================== MT6983-compatible I2C5 PIO (0x11017000) ==================== */

typedef struct {
  uint16_t mask;
  uint16_t ctrl;
  uint16_t addr;
  uint16_t wlen;
  uint16_t rlen;
  uint16_t xact;
} I2C5_SAVED;

static int I2c5SaveAndPrepare(SC89890H_I2C5_DEV *dev, I2C5_SAVED *s) {
  if (dev->ops.read16(dev->ops.ctx, I2C_START) != 0U) return 0;
  s->mask = dev->ops.read16(dev->ops.ctx, I2C_IRQ_MASK);
  s->ctrl = dev->ops.read16(dev->ops.ctx, I2C_CONTROL);
  s->addr = dev->ops.read16(dev->ops.ctx, I2C_SLAVE_ADDR1);
  s->wlen = dev->ops.read16(dev->ops.ctx, I2C_WRITE_LEN);
  s->rlen = dev->ops.read16(dev->ops.ctx, I2C_READ_LEN);
  s->xact = dev->ops.read16(dev->ops.ctx, I2C_TRANSACTIONS);

  /* Mask transfer IRQs during PIO poll (handles inherited MASK=0x03F8 cleanly). */
  dev->ops.write16(dev->ops.ctx, I2C_IRQ_MASK, (uint16_t)(s->mask & ~I2C_IRQ_BITS));
  dev->ops.write16(dev->ops.ctx, I2C_IRQ_STATUS, I2C_IRQ_BITS);
  dev->ops.write16(dev->ops.ctx, I2C_FIFO_CLEAR, 1U);
  if ((dev->ops.read16(dev->ops.ctx, I2C_IRQ_STATUS) & I2C_IRQ_BITS) != 0U) {
    dev->ops.write16(dev->ops.ctx, I2C_IRQ_MASK, s->mask);
    return 0;
  }
  return 1;
}

static int I2c5Restore(SC89890H_I2C5_DEV *dev, const I2C5_SAVED *s) {
  dev->ops.write16(dev->ops.ctx, I2C_FIFO_CLEAR, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_IRQ_STATUS, I2C_IRQ_BITS);
  dev->ops.write16(dev->ops.ctx, I2C_SLAVE_ADDR1, s->addr);
  dev->ops.write16(dev->ops.ctx, I2C_WRITE_LEN, s->wlen);
  dev->ops.write16(dev->ops.ctx, I2C_READ_LEN, s->rlen);
  dev->ops.write16(dev->ops.ctx, I2C_TRANSACTIONS, s->xact);
  dev->ops.write16(dev->ops.ctx, I2C_CONTROL, s->ctrl);
  dev->ops.write16(dev->ops.ctx, I2C_IRQ_MASK, s->mask);
  return dev->ops.read16(dev->ops.ctx, I2C_START) == 0U &&
         (dev->ops.read16(dev->ops.ctx, I2C_IRQ_STATUS) & I2C_IRQ_BITS) == 0U;
}

void Sc89890hI2c5Init(SC89890H_I2C5_DEV *dev, const MTK_BAT_MMIO_OPS *ops) {
  if (!dev || !ops) return;
  dev->ops = *ops;
  dev->faulted = 0U;
  dev->tx_count = 0U;
  dev->err_count = 0U;
}

int Sc89890hI2c5Sc8989xReadByte(SC89890H_I2C5_DEV *dev, uint8_t reg, uint8_t *out) {
  I2C5_SAVED s;
  uint32_t polls = I2C_MAX_POLLS;
  if (!dev || !out || dev->faulted || !dev->ops.read16 || !dev->ops.write16 ||
      !dev->ops.read8 || !dev->ops.write8 || !dev->ops.stall_us) {
    return 0;
  }
  if (!I2c5SaveAndPrepare(dev, &s)) {
    dev->err_count++;
    return 0;
  }

  dev->ops.write16(dev->ops.ctx, I2C_CONTROL, (uint16_t)((s.ctrl & ~I2C_CTRL_XFER) | I2C_DIR_RESTART));
  dev->ops.write16(dev->ops.ctx, I2C_SLAVE_ADDR1, I2C_SC8989X_ADDR);
  dev->ops.write16(dev->ops.ctx, I2C_FIFO_CLEAR, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_WRITE_LEN, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_READ_LEN, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_TRANSACTIONS, 2U);
  dev->ops.write8(dev->ops.ctx, I2C_DATA, reg);
  dev->ops.write16(dev->ops.ctx, I2C_START, 1U);

  while (polls--) {
    uint16_t sta = dev->ops.read16(dev->ops.ctx, I2C_IRQ_STATUS);
    if (sta & I2C_ERROR) {
      I2c5Restore(dev, &s);
      dev->err_count++;
      return 0;
    }
    if (sta & I2C_DONE) {
      uint8_t val = dev->ops.read8(dev->ops.ctx, I2C_DATA);
      if (!I2c5Restore(dev, &s)) {
        dev->err_count++;
        dev->faulted = 1U;
        return 0;
      }
      *out = val;
      dev->tx_count++;
      return 1;
    }
    dev->ops.stall_us(dev->ops.ctx, 10U);
  }
  dev->err_count++;
  dev->faulted = 1U;
  return 0;
}

int Sc89890hI2c5Sc8989xWriteByte(SC89890H_I2C5_DEV *dev, uint8_t reg, uint8_t value) {
  I2C5_SAVED s;
  uint32_t polls = I2C_MAX_POLLS;
  if (!dev || dev->faulted || !dev->ops.read16 || !dev->ops.write16 ||
      !dev->ops.write8 || !dev->ops.stall_us) {
    return 0;
  }
  if (!I2c5SaveAndPrepare(dev, &s)) {
    dev->err_count++;
    return 0;
  }

  dev->ops.write16(dev->ops.ctx, I2C_CONTROL, (uint16_t)(s.ctrl & ~I2C_CTRL_XFER));
  dev->ops.write16(dev->ops.ctx, I2C_SLAVE_ADDR1, I2C_SC8989X_ADDR);
  dev->ops.write16(dev->ops.ctx, I2C_FIFO_CLEAR, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_WRITE_LEN, 2U);
  dev->ops.write16(dev->ops.ctx, I2C_TRANSACTIONS, 1U);
  dev->ops.write8(dev->ops.ctx, I2C_DATA, reg);
  dev->ops.write8(dev->ops.ctx, I2C_DATA, value);
  dev->ops.write16(dev->ops.ctx, I2C_START, 1U);

  while (polls--) {
    uint16_t sta = dev->ops.read16(dev->ops.ctx, I2C_IRQ_STATUS);
    if (sta & I2C_ERROR) {
      I2c5Restore(dev, &s);
      dev->err_count++;
      return 0;
    }
    if (sta & I2C_DONE) {
      if (!I2c5Restore(dev, &s)) {
        dev->err_count++;
        dev->faulted = 1U;
        return 0;
      }
      dev->tx_count++;
      return 1;
    }
    dev->ops.stall_us(dev->ops.ctx, 10U);
  }
  dev->err_count++;
  dev->faulted = 1U;
  return 0;
}

static int I2c5SlaveReadChunk(SC89890H_I2C5_DEV *dev, uint16_t slave8, uint8_t reg,
                              uint8_t *out, uint32_t len) {
  I2C5_SAVED s;
  uint32_t polls = I2C_MAX_POLLS;
  uint32_t i;
  if (!dev || !out || len == 0U || len > 8U || dev->faulted ||
      !dev->ops.read16 || !dev->ops.write16 || !dev->ops.read8 ||
      !dev->ops.write8 || !dev->ops.stall_us) {
    return 0;
  }
  if (!I2c5SaveAndPrepare(dev, &s)) return 0;

  dev->ops.write16(dev->ops.ctx, I2C_CONTROL, (uint16_t)((s.ctrl & ~I2C_CTRL_XFER) | I2C_DIR_RESTART));
  dev->ops.write16(dev->ops.ctx, I2C_SLAVE_ADDR1, slave8);
  dev->ops.write16(dev->ops.ctx, I2C_FIFO_CLEAR, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_WRITE_LEN, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_READ_LEN, (uint16_t)len);
  dev->ops.write16(dev->ops.ctx, I2C_TRANSACTIONS, 2U);
  dev->ops.write8(dev->ops.ctx, I2C_DATA, reg);
  dev->ops.write16(dev->ops.ctx, I2C_START, 1U);

  while (polls--) {
    uint16_t sta = dev->ops.read16(dev->ops.ctx, I2C_IRQ_STATUS);
    if (sta & I2C_ERROR) {
      (void)I2c5Restore(dev, &s);
      return 0;
    }
    if (sta & I2C_DONE) {
      for (i = 0U; i < len; ++i) out[i] = dev->ops.read8(dev->ops.ctx, I2C_DATA);
      if (!I2c5Restore(dev, &s)) {
        dev->err_count++;
        dev->faulted = 1U;
        return 0;
      }
      dev->tx_count++;
      return 1;
    }
    dev->ops.stall_us(dev->ops.ctx, 10U);
  }
  (void)I2c5Restore(dev, &s);
  return 0;
}

static int I2c5SlaveWriteChunk(SC89890H_I2C5_DEV *dev, uint16_t slave8, uint8_t reg,
                               const uint8_t *data, uint32_t len) {
  I2C5_SAVED s;
  uint32_t polls = I2C_MAX_POLLS;
  uint32_t i;
  if (!dev || !data || len == 0U || len > 7U || dev->faulted ||
      !dev->ops.read16 || !dev->ops.write16 || !dev->ops.write8 || !dev->ops.stall_us) {
    return 0;
  }
  if (!I2c5SaveAndPrepare(dev, &s)) return 0;

  dev->ops.write16(dev->ops.ctx, I2C_CONTROL, (uint16_t)(s.ctrl & ~I2C_CTRL_XFER));
  dev->ops.write16(dev->ops.ctx, I2C_SLAVE_ADDR1, slave8);
  dev->ops.write16(dev->ops.ctx, I2C_FIFO_CLEAR, 1U);
  dev->ops.write16(dev->ops.ctx, I2C_WRITE_LEN, (uint16_t)(len + 1U));
  dev->ops.write16(dev->ops.ctx, I2C_TRANSACTIONS, 1U);
  dev->ops.write8(dev->ops.ctx, I2C_DATA, reg);
  for (i = 0U; i < len; ++i) dev->ops.write8(dev->ops.ctx, I2C_DATA, data[i]);
  dev->ops.write16(dev->ops.ctx, I2C_START, 1U);

  while (polls--) {
    uint16_t sta = dev->ops.read16(dev->ops.ctx, I2C_IRQ_STATUS);
    if (sta & I2C_ERROR) {
      (void)I2c5Restore(dev, &s);
      return 0;
    }
    if (sta & I2C_DONE) {
      if (!I2c5Restore(dev, &s)) {
        dev->err_count++;
        dev->faulted = 1U;
        return 0;
      }
      dev->tx_count++;
      return 1;
    }
    dev->ops.stall_us(dev->ops.ctx, 10U);
  }
  (void)I2c5Restore(dev, &s);
  return 0;
}

int Sc89890hI2c5Aw35615ReadBytes(SC89890H_I2C5_DEV *dev, uint8_t reg, uint8_t *out, uint32_t len) {
  uint32_t off = 0U;
  if (!dev || !out || len == 0U) return 0;
  while (off < len) {
    uint32_t chunk = (len - off > 8U) ? 8U : (len - off);
    uint8_t r = (reg == 0x43U) ? 0x43U : (uint8_t)(reg + off);
    if (!I2c5SlaveReadChunk(dev, I2C_AW35615_ADDR, r, out + off, chunk)) return 0;
    off += chunk;
  }
  return 1;
}

int Sc89890hI2c5Aw35615WriteBytes(SC89890H_I2C5_DEV *dev, uint8_t reg, const uint8_t *data, uint32_t len) {
  uint32_t off = 0U;
  if (!dev || !data || len == 0U) return 0;
  while (off < len) {
    uint32_t chunk = (len - off > 7U) ? 7U : (len - off);
    uint8_t r = (reg == 0x43U) ? 0x43U : (uint8_t)(reg + off);
    if (!I2c5SlaveWriteChunk(dev, I2C_AW35615_ADDR, r, data + off, chunk)) return 0;
    off += chunk;
  }
  return 1;
}
