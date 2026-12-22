/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Freestanding MMIO transport for MT6789 PMIC Wrapper SWINF2 (0x10026000),
 * MT6358/MT6366 AUXADC/FGADC/RTC, and MT6983-compatible I2C5 PIO (0x11017000)
 * targeting SouthChip SC89890H (7-bit address 0x6A).
 */
#ifndef MTK_BAT_BATTERY_HW_IO_H_
#define MTK_BAT_BATTERY_HW_IO_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  void *ctx;
  uint32_t (*read32)(void *ctx, uint32_t offset);
  void (*write32)(void *ctx, uint32_t offset, uint32_t value);
  uint16_t (*read16)(void *ctx, uint32_t offset);
  void (*write16)(void *ctx, uint32_t offset, uint16_t value);
  uint8_t (*read8)(void *ctx, uint32_t offset);
  void (*write8)(void *ctx, uint32_t offset, uint8_t value);
  void (*stall_us)(void *ctx, uint32_t us);
} MTK_BAT_MMIO_OPS;

typedef struct {
  MTK_BAT_MMIO_OPS ops;
  uint32_t faulted;
  uint32_t tx_count;
  uint32_t err_count;
} MT6366_PWRAP_DEV;

typedef struct {
  MTK_BAT_MMIO_OPS ops;
  uint32_t faulted;
  uint32_t tx_count;
  uint32_t err_count;
} SC89890H_I2C5_DEV;

typedef struct {
  uint32_t vbat_mv;
  uint16_t vbat_raw;
  uint32_t bat_temp_mv;
  uint16_t bat_temp_raw;
  int32_t  ibat_ma_x10;
  int32_t  car_units;
  uint16_t fg_cur_raw;
  uint16_t fg_car_low;
  uint16_t fg_car_high;
  uint8_t  rtc_soc_pct;   /* 0..100 or 0xFF */
  uint8_t  con0_soc_pct;  /* 0..100 or 0xFF */
  uint8_t  vbat_valid;
  uint8_t  temp_mv_valid;
  uint8_t  gauge_valid;
  uint8_t  rtc_valid;
} MT6366_PMIC_BAT_READOUT;

void Mt6366PwrapInit(MT6366_PWRAP_DEV *dev, const MTK_BAT_MMIO_OPS *ops);
int Mt6366PwrapRead16(MT6366_PWRAP_DEV *dev, uint16_t pmic_reg, uint16_t *out);
int Mt6366PwrapWrite16(MT6366_PWRAP_DEV *dev, uint16_t pmic_reg, uint16_t value);

int Mt6366PmicReadBatAdc(MT6366_PWRAP_DEV *dev, uint16_t *raw_out, uint32_t *mv_out);
int Mt6366PmicReadBatTempAdc(MT6366_PWRAP_DEV *dev, uint16_t *raw_out, uint32_t *mv_out);
int Mt6366PmicReadGaugeSnapshot(MT6366_PWRAP_DEV *dev, uint32_t r_fg, uint32_t tune,
                             uint16_t *cur_raw_out, uint16_t *car_lo_out, uint16_t *car_hi_out,
                             int32_t *ibat_ma_x10_out, int32_t *car_units_out);
int Mt6366PmicReadStoredSoc(MT6366_PWRAP_DEV *dev, uint8_t *rtc_soc_out, uint8_t *con0_soc_out);
int Mt6366PmicSampleBattery(MT6366_PWRAP_DEV *dev, uint32_t r_fg, uint32_t tune,
                         MT6366_PMIC_BAT_READOUT *out);

void Sc89890hI2c5Init(SC89890H_I2C5_DEV *dev, const MTK_BAT_MMIO_OPS *ops);
int Sc89890hI2c5Sc8989xReadByte(SC89890H_I2C5_DEV *dev, uint8_t reg, uint8_t *out);
int Sc89890hI2c5Sc8989xWriteByte(SC89890H_I2C5_DEV *dev, uint8_t reg, uint8_t value);
int Sc89890hI2c5Aw35615ReadBytes(SC89890H_I2C5_DEV *dev, uint8_t reg, uint8_t *out, uint32_t len);
int Sc89890hI2c5Aw35615WriteBytes(SC89890H_I2C5_DEV *dev, uint8_t reg, const uint8_t *data, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* MTK_BAT_BATTERY_HW_IO_H_ */
