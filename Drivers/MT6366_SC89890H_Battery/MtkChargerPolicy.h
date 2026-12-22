/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Portable, fail-closed SouthChip SC89890H charger telemetry decoder and
 * JEITA + VINDPM-guarded charging policy controller for MT6789.
 *
 * Register contracts derived strictly from shipped MT6789 sc8989x_charger.ko
 * (SHA-256 6a4a29f0315678aa7387acdc7e907c371f5c75a84ee6671c4069608b8a43e7e1)
 * and stock vendor_boot/dtb/0.dts.
 */
#ifndef MTK_BAT_CHARGER_POLICY_H_
#define MTK_BAT_CHARGER_POLICY_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SC89890H_REG_COUNT     0x15U
#define MTK_BAT_SC89890H_EXPECTED_PN  4U    /* REG14[5:3] = 100b -> 0x64 observed */

/* Verified hard safety caps from stock MT6789 0.dts & sc8989x_charger.ko */
#define SC89890H_CHG_MAX_VREG_MV       4400U /* usb-vreg = 0x1130 */
#define SC89890H_CHG_JEITA_VREG_MV     4208U /* reduced CV for cool/warm JEITA zones */
#define SC89890H_CHG_MIN_VINDPM_MV     4500U
#define SC89890H_CHG_DEFAULT_VINDPM_MV 4500U /* 4.5 V floor avoids false droop under 2A cable drop */
#define SC89890H_CHG_PD9V_VINDPM_MV    8200U /* 9V PD / HVDCP input-voltage floor */
#define SC89890H_CHG_MAX_IINLIM_MA     3000U /* sc8989x_set_input_current_limit cap */
#define SC89890H_CHG_MAX_ICHG_MA       3000U /* conservative cap below DT ichg_limit 3600 mA */
#define SC89890H_CHG_JEITA_ICHG_MA     540U

typedef enum {
  SC89890H_CHG_POLICY_AUTO = 0,       /* Adapter-type based + VINDPM-guarded adaptive for Unknown */
  SC89890H_CHG_POLICY_USB500 = 1,     /* Strict 500 mA input / 540 mA charge */
  SC89890H_CHG_POLICY_AC1500 = 2,     /* 1500 mA input / 1500 mA charge (VINDPM + JEITA guarded) */
  SC89890H_CHG_POLICY_AC2050 = 3,     /* 2050 mA input / 2040 mA charge (recovery DCP limit) */
  SC89890H_CHG_POLICY_AC3000 = 4,     /* 3000 mA input / 3000 mA charge (high-power wall adapter) */
  SC89890H_CHG_POLICY_CHARGE_OFF = 5, /* Disable battery charging (CHG_CONFIG = 0), keep VSYS */
  SC89890H_CHG_POLICY_READ_ONLY = 6   /* Never write any charger register */
} MTK_BAT_CHARGER_POLICY_MODE;

typedef enum {
  MTK_BAT_JEITA_UNKNOWN = 0, /* NTC invalid: conservative safe limit */
  MTK_BAT_JEITA_COLD = 1,    /* < 0.0 C: charging disabled */
  MTK_BAT_JEITA_COOL = 2,    /* 0.0 .. 9.9 C: reduced CV & ICHG */
  MTK_BAT_JEITA_NORMAL = 3,  /* 10.0 .. 44.9 C: normal charging */
  MTK_BAT_JEITA_WARM = 4,    /* 45.0 .. 49.9 C: reduced CV & ICHG */
  MTK_BAT_JEITA_HOT = 5      /* >= 50.0 C or NTC fault: charging disabled */
} MTK_BAT_JEITA_ZONE;

typedef enum {
  MTK_BAT_VBUS_NONE = 0,
  MTK_BAT_VBUS_SDP = 1,
  MTK_BAT_VBUS_CDP = 2,
  MTK_BAT_VBUS_DCP = 3,
  MTK_BAT_VBUS_HVDCP = 4,
  MTK_BAT_VBUS_UNKNOWN = 5,
  MTK_BAT_VBUS_NONSTD = 6,
  MTK_BAT_VBUS_OTG = 7
} SC89890H_VBUS_TYPE;

typedef struct {
  uint8_t  raw[SC89890H_REG_COUNT];
  uint8_t  valid;
  uint8_t  chip_pn;
  uint8_t  chip_rev;
  uint8_t  vbus_gd;
  uint8_t  pg_stat;
  uint8_t  vbus_stat;     /* SC89890H_VBUS_TYPE */
  uint8_t  chrg_stat;     /* 0=NotChg, 1=Pre, 2=Fast, 3=Done */
  uint8_t  vsys_stat;
  uint8_t  fault_reg;     /* REG0C raw */
  uint8_t  en_hiz;
  uint8_t  en_ilim;
  uint8_t  chg_config;
  uint8_t  otg_config;
  uint8_t  watchdog_bits;
  uint8_t  conv_rate;
  uint8_t  force_vindpm;
  uint8_t  vdpm_stat;
  uint8_t  idpm_stat;
  uint32_t vbus_mv;
  uint32_t vbat_mv;
  uint32_t vsys_mv;
  uint32_t ichgr_ma;
  uint32_t iinlim_ma;
  uint32_t ichg_ma;
  uint32_t vreg_mv;
  uint32_t vindpm_mv;
  uint32_t idpm_lim_ma;
} SC89890H_DECODED;

typedef struct {
  uint8_t  should_apply;
  uint8_t  jeita_zone;
  uint8_t  chg_enable;
  uint8_t  enable_adc_conv;
  uint8_t  enable_hvdcp;
  uint8_t  pulse_force_dpdm;
  uint32_t iinlim_ma;
  uint32_t ichg_ma;
  uint32_t vreg_mv;
  uint32_t vindpm_mv;
} MTK_BAT_CHARGER_TARGET;

typedef struct {
  uint32_t adaptive_iinlim_ma;
  uint32_t adaptive_ceiling_ma;
  uint32_t stable_ticks;
  uint8_t  prev_vbus_gd;
  uint8_t  quarantined;
  uint8_t  dpdm_forced_this_attach;
  uint8_t  pd_contract_ok;
  uint16_t typec_rp_ma;
  uint16_t pd_mv;
  uint16_t pd_ma;
  uint16_t reserved_u16;
  uint32_t write_count;
  uint32_t error_count;
} MTK_BAT_CHARGER_CTRL_STATE;

typedef struct {
  void *ctx;
  int (*read_reg)(void *ctx, uint8_t reg, uint8_t *out);
  int (*write_reg)(void *ctx, uint8_t reg, uint8_t val);
} SC89890H_REG_IO;

void Mtk6366Sc8989xDecodeSnapshot(const uint8_t regs[SC89890H_REG_COUNT],
                              SC89890H_DECODED *out);

uint8_t Mtk6366Sc8989xEncodeIinlim(uint32_t ma);
uint8_t Mtk6366Sc8989xEncodeIchg(uint32_t ma);
uint8_t Mtk6366Sc8989xEncodeVreg(uint32_t mv);
uint8_t Mtk6366Sc8989xEncodeVindpm(uint32_t mv);

MTK_BAT_JEITA_ZONE Sc89890hChargerClassifyJeita(uint8_t temp_valid, int32_t temp_deci_c,
                                       uint8_t fault_reg);

void Sc89890hChargerComputeTarget(MTK_BAT_CHARGER_CTRL_STATE *ctrl,
                             const SC89890H_DECODED *dec,
                             uint8_t temp_valid, int32_t temp_deci_c,
                             MTK_BAT_CHARGER_POLICY_MODE mode,
                             MTK_BAT_CHARGER_TARGET *out);

/* Read all 21 SC89890H registers (0x00..0x14) and decode. Returns 1 on success. */
int Sc89890hChargerReadAll(const SC89890H_REG_IO *io, SC89890H_DECODED *out);

/* Apply computed target with minimal register diff, verifying Chip PN==4 and OTG==0.
 * Returns 1 on success (including no-op), 0 on error (quarantines writes on fault). */
int Sc89890hChargerApplyTarget(const SC89890H_REG_IO *io,
                          MTK_BAT_CHARGER_CTRL_STATE *ctrl,
                          const SC89890H_DECODED *cur,
                          const MTK_BAT_CHARGER_TARGET *target);

#ifdef __cplusplus
}
#endif

#endif /* MTK_BAT_CHARGER_POLICY_H_ */
