/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * Freestanding MT6789 (MT6789 + MT6366 + dual AW87559 quad speakers)
 * Audio Hardware Engine.
 */
#include "MtkAudioCore.h"

/* Stock MT6789 AW87559 "Music" profile extracted byte-for-byte from
 * vendor/firmware/aw87xxx_acf.bin (40 register writes). */
const AW87559_REG_PAIR gAw87391MusicProfile[AW87559_MUSIC_PAIR_COUNT] = {
  { 0x62u, 0xB5u }, { 0x78u, 0x39u }, { 0x79u, 0xE5u }, { 0x77u, 0xC1u },
  { 0x77u, 0xC1u }, { 0x78u, 0x7Au }, { 0x79u, 0x6Cu }, { 0x77u, 0x81u },
  { 0x66u, 0x69u }, { 0x58u, 0xBCu }, { 0x02u, 0x49u }, { 0x03u, 0x0Au },
  { 0x04u, 0x80u }, { 0x05u, 0x05u }, { 0x06u, 0x0Cu }, { 0x07u, 0x85u },
  { 0x08u, 0x4Eu }, { 0x09u, 0x0Bu }, { 0x0Au, 0x08u }, { 0x0Bu, 0x4Bu },
  { 0x0Cu, 0x03u }, { 0x0Du, 0x77u }, { 0x0Eu, 0x7Au }, { 0x0Fu, 0x51u },
  { 0x10u, 0x58u }, { 0x60u, 0x26u }, { 0x61u, 0x15u }, { 0x63u, 0x5Au },
  { 0x64u, 0xD5u }, { 0x65u, 0x57u }, { 0x67u, 0x28u }, { 0x68u, 0x35u },
  { 0x69u, 0x98u }, { 0x70u, 0x1Cu }, { 0x71u, 0x9Cu }, { 0x72u, 0x33u },
  { 0x73u, 0x40u }, { 0x74u, 0x6Cu }, { 0x01u, 0x78u }, { 0xFFu, 0x00u }
};

/* Quarter-wave sine table (65 entries, 0..pi/2, scaled to 0..32767) */
static const uint16_t kQuarterSine[65] = {
      0u,   804u,  1608u,  2410u,  3212u,  4011u,  4808u,  5602u,
   6393u,  7179u,  7962u,  8739u,  9512u, 10278u, 11039u, 11793u,
  12539u, 13279u, 14010u, 14732u, 15446u, 16151u, 16846u, 17530u,
  18204u, 18868u, 19519u, 20159u, 20787u, 21403u, 22005u, 22594u,
  23170u, 23731u, 24279u, 24811u, 25329u, 25832u, 26319u, 26790u,
  27245u, 27683u, 28105u, 28510u, 28898u, 29268u, 29621u, 29956u,
  30273u, 30571u, 30852u, 31113u, 31356u, 31580u, 31785u, 31971u,
  32137u, 32285u, 32412u, 32521u, 32609u, 32678u, 32728u, 32757u,
  32767u
};

/* Q15 attenuation table for 0 dB .. -64 dB (index = -dB), round(32768 * 10^(-dB/20)) */
static const uint16_t kNegDbToQ15[65] = {
  32768u, 29205u, 26029u, 23198u, 20675u, 18427u, 16423u, 14637u,
  13045u, 11627u, 10362u,  9235u,  8231u,  7336u,  6538u,  5827u,
   5193u,  4629u,  4125u,  3677u,  3277u,  2920u,  2603u,  2320u,
   2068u,  1843u,  1642u,  1464u,  1305u,  1163u,  1036u,   924u,
    823u,   734u,   654u,   583u,   519u,   463u,   413u,   368u,
    328u,   292u,   260u,   232u,   207u,   184u,   164u,   146u,
    130u,   116u,   104u,    92u,    82u,    73u,    65u,    58u,
     52u,    46u,    41u,    37u,    33u,    29u,    26u,    23u,
     21u
};

/* ==================== Low-level Helpers ==================== */

static uint32_t R32(const MTK_AUDIO_OPS *ops, MTK_AUDIO_REGION reg, uint32_t off) {
  return ops->mmio_read32(ops->ctx, reg, off);
}

static void W32(const MTK_AUDIO_OPS *ops, MTK_AUDIO_REGION reg, uint32_t off, uint32_t val) {
  ops->mmio_write32(ops->ctx, reg, off, val);
}

static void U32(const MTK_AUDIO_OPS *ops, MTK_AUDIO_REGION reg, uint32_t off,
                uint32_t mask, uint32_t val) {
  uint32_t cur = R32(ops, reg, off);
  W32(ops, reg, off, (cur & ~mask) | (val & mask));
}

static void DelayUs(const MTK_AUDIO_OPS *ops, uint32_t us) {
  if (ops && ops->delay_us && us > 0u) {
    ops->delay_us(ops->ctx, us);
  }
}

/* ==================== Strict MT6366 Audio Register Allowlist ==================== */

int MtkAw87391AudioIsAllowedPmicReg(uint16_t reg) {
  /* Even-aligned 16-bit PMIC registers belonging strictly to MT6366 audio codec */
  if ((reg & 1u) != 0u) return 0;
  if (reg == MT6366_GPIO_DIR0) return 1;
  if (reg >= MT6366_GPIO_MODE2 && reg <= MT6366_GPIO_MODE3_CLR) return 1;
  if (reg == MT6366_TOP_CKPDN_CON0) return 1;
  if (reg == MT6366_DCXO_CW14) return 1;
  if (reg == MT6366_LDO_VAUD28_CON0) return 1;
  if (reg >= 0x2200u && reg <= 0x2492u) return 1;
  return 0;
}

static int PmicRead(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint16_t reg, uint16_t *out) {
  if (!ops || !ops->pmic_read16 || !out || !MtkAw87391AudioIsAllowedPmicReg(reg)) {
    if (st) st->pmic_err_count++;
    return 0;
  }
  if (!ops->pmic_read16(ops->ctx, reg, out)) {
    if (st) st->pmic_err_count++;
    return 0;
  }
  return 1;
}

static int PmicWrite(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint16_t reg, uint16_t val) {
  if (!ops || !ops->pmic_write16 || !MtkAw87391AudioIsAllowedPmicReg(reg)) {
    if (st) st->pmic_err_count++;
    return 0;
  }
  if (!ops->pmic_write16(ops->ctx, reg, val)) {
    if (st) st->pmic_err_count++;
    return 0;
  }
  return 1;
}

static int PmicUpdate(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                      uint16_t reg, uint16_t mask, uint16_t val) {
  uint16_t cur = 0u;
  if (!PmicRead(ops, st, reg, &cur)) return 0;
  return PmicWrite(ops, st, reg, (uint16_t)((cur & (uint16_t)~mask) | (val & mask)));
}

/* ==================== MT6789 APLL Math (clk-pll.c exact) ==================== */

void MtkAw87391AudioCalcPllParams(uint32_t target_hz, uint32_t *pcw_out, uint32_t *postdiv_out) {
  uint32_t freq = target_hz;
  uint32_t shift = 0u;
  uint32_t pd = 1u;
  uint64_t vco_shifted;
  uint32_t pcwfbits = MTK_AUD_PLL_PCW_BITS - MTK_AUD_PLL_INTEGER_BITS; /* 24 */

  if ((uint64_t)freq > MTK_AUD_PLL_FMAX_HZ) {
    freq = (uint32_t)MTK_AUD_PLL_FMAX_HZ;
  }
  for (shift = 0u; shift < 5u; ++shift) {
    pd = 1u << shift;
    if ((uint64_t)freq * (uint64_t)pd >= MTK_AUD_PLL_FMIN_HZ) {
      break;
    }
  }
  vco_shifted = ((uint64_t)freq << shift) << pcwfbits;
  if (pcw_out) *pcw_out = (uint32_t)(vco_shifted / (uint64_t)MTK_AUD_CLK26M_HZ);
  if (postdiv_out) *postdiv_out = pd;
}

uint32_t MtkAw87391AudioRecalcPllHz(uint32_t pcw, uint32_t postdiv) {
  uint32_t pcwfbits = MTK_AUD_PLL_PCW_BITS - MTK_AUD_PLL_INTEGER_BITS; /* 24 */
  uint64_t vco = (uint64_t)MTK_AUD_CLK26M_HZ * (uint64_t)pcw;
  uint64_t rem_mask = (1ULL << pcwfbits) - 1ULL;
  uint64_t carry = ((vco & rem_mask) != 0ULL) ? 1ULL : 0ULL;
  vco = (vco >> pcwfbits) + carry;
  if (postdiv == 0u) postdiv = 1u;
  return (uint32_t)((vco + (uint64_t)(postdiv - 1u)) / (uint64_t)postdiv);
}

static uint32_t PostdivToField(uint32_t postdiv) {
  uint32_t field = 0u;
  while (postdiv > 1u && field < 7u) {
    postdiv >>= 1;
    field++;
  }
  return field;
}

/* ==================== State Init ==================== */

void MtkAw87391AudioStateInit(MTK_AUDIO_STATE *st, uint8_t has_scpsys_infra_gpio) {
  if (!st) return;
  st->amp_left_present = 0u;
  st->amp_right_present = 0u;
  st->amp_left_id = 0u;
  st->amp_right_id = 0u;
  st->has_scpsys_infra_gpio = has_scpsys_infra_gpio ? 1u : 0u;
  st->codec_enabled = 0u;
  st->mic_codec_enabled = 0u;
  st->amps_enabled = 0u;
  st->afe_running = 0u;
  st->afe_ul_running = 0u;
  st->muted = 0u;
  st->mic_muted = 0u;
  st->zcd_gain_idx = MT6366_DL_GAIN_0DB;
  st->mic_pga_gain_idx = MT6366_MIC_PGA_GAIN_18DB;
  st->sample_rate = 48000u;
  st->sram_buf_bytes = 0u;
  st->period_frames = 0u;
  st->ul_sample_rate = 48000u;
  st->ul_sram_buf_bytes = 0u;
  st->ul_period_frames = 0u;
  st->irq_count = 0u;
  st->ul_irq_count = 0u;
  st->i2c6_err_count = 0u;
  st->pmic_err_count = 0u;
}

/* ==================== GPIO Pinmux Helpers (pinctrl-mt6789.c) ==================== */

static void GpioSetMode(const MTK_AUDIO_OPS *ops, uint32_t pin, uint32_t mode) {
  uint32_t reg = MTK_AUD_GPIO_MODE_BASE + (pin / 8u) * 0x10u;
  uint32_t shift = (pin % 8u) * 4u;
  U32(ops, MTK_AUD_REG_GPIO, reg, 0xFu << shift, (mode & 0x7u) << shift);
}

static void GpioSetOutput(const MTK_AUDIO_OPS *ops, uint32_t pin, uint8_t high) {
  uint32_t dir_reg = MTK_AUD_GPIO_DIR_BASE + (pin / 32u) * 0x10u;
  uint32_t out_reg = MTK_AUD_GPIO_DOUT_BASE + (pin / 32u) * 0x10u;
  uint32_t bit = 1u << (pin % 32u);
  GpioSetMode(ops, pin, 0u);
  U32(ops, MTK_AUD_REG_GPIO, out_reg, bit, high ? bit : 0u);
  U32(ops, MTK_AUD_REG_GPIO, dir_reg, bit, bit);
}

/* ==================== TOPCKGEN Mux Helper ==================== */

static void TopMuxSet(const MTK_AUDIO_OPS *ops,
                      uint32_t set_off, uint32_t clr_off,
                      uint32_t pdn_bit, uint32_t sel_mask,
                      uint32_t sel_val, uint32_t upd1_bit) {
  /* Clear PDN + old selector atomically, set new selector, then trigger update */
  W32(ops, MTK_AUD_REG_TOPCKGEN, clr_off, pdn_bit | sel_mask);
  if ((sel_val & sel_mask) != 0u) {
    W32(ops, MTK_AUD_REG_TOPCKGEN, set_off, sel_val & sel_mask);
  }
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_UPDATE1, upd1_bit);
}

/* ==================== UEFI Boot Pre-Init (SCPSYS + INFRACFG + GPIO) ==================== */

int MtkAw87391AudioBootPreInit(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  uint32_t polls;
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;
  if (!st->has_scpsys_infra_gpio) return 1;

  /* 1. Ungate basic clocks needed for MT6789_POWER_DOMAIN_AUDIO & I2C6 */
  TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_7_SET, MTK_AUD_TOP_CLK_CFG_7_CLR,
            MTK_AUD_TOP_AUDIO_PDN, MTK_AUD_TOP_AUDIO_MASK, 0u, MTK_AUD_TOP_AUDIO_UPD1);
  TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_8_SET, MTK_AUD_TOP_CLK_CFG_8_CLR,
            MTK_AUD_TOP_AUD_INTBUS_PDN, MTK_AUD_TOP_AUD_INTBUS_MASK, 0u, MTK_AUD_TOP_AUD_INTBUS_UPD1);
  /* Ensure I2C top mux is ungated without altering its verified UNIVPLL parent */
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_10_CLR, MTK_AUD_TOP_I2C_PDN);
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_UPDATE1, MTK_AUD_TOP_I2C_UPD1);

  W32(ops, MTK_AUD_REG_INFRACFG, MTK_AUD_INFRA_CG0_CLR, MTK_AUD_INFRA_CG0_I2C_PSEUDO);
  W32(ops, MTK_AUD_REG_INFRACFG, MTK_AUD_INFRA_CG1_CLR, MTK_AUD_INFRA_CG1_AUDIO);
  W32(ops, MTK_AUD_REG_INFRACFG, MTK_AUD_INFRA_CG2_CLR, MTK_AUD_INFRA_CG2_AUDIO26M);
  U32(ops, MTK_AUD_REG_INFRACFG, MTK_AUD_INFRA_PERI_BUS_DCM_CTRL,
      MTK_AUD_INFRA_PERI_AUDIO_DCM, MTK_AUD_INFRA_PERI_AUDIO_DCM);

  /* 2. Power on MT6789_POWER_DOMAIN_AUDIO (mtk-scpsys.c:566-615) */
  if (((R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_PWR_STATUS) & MTK_AUD_SCPSYS_AUDIO_STA_BIT) == 0u) ||
      ((R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_PWR_STATUS_2ND) & MTK_AUD_SCPSYS_AUDIO_STA_BIT) == 0u)) {
    U32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON, MTK_AUD_SCPSYS_PWR_ON, MTK_AUD_SCPSYS_PWR_ON);
    U32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON, MTK_AUD_SCPSYS_PWR_ON_2ND, MTK_AUD_SCPSYS_PWR_ON_2ND);
    for (polls = 0u; polls < 1000u; ++polls) {
      uint32_t s1 = R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_PWR_STATUS);
      uint32_t s2 = R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_PWR_STATUS_2ND);
      if ((s1 & MTK_AUD_SCPSYS_AUDIO_STA_BIT) && (s2 & MTK_AUD_SCPSYS_AUDIO_STA_BIT)) break;
      DelayUs(ops, 10u);
    }
    if (((R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_PWR_STATUS) & MTK_AUD_SCPSYS_AUDIO_STA_BIT) == 0u) ||
        ((R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_PWR_STATUS_2ND) & MTK_AUD_SCPSYS_AUDIO_STA_BIT) == 0u)) {
      return 0;
    }
    DelayUs(ops, 100u);
    U32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON, MTK_AUD_SCPSYS_PWR_CLK_DIS, 0u);
    U32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON, MTK_AUD_SCPSYS_PWR_ISO, 0u);
    U32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON, MTK_AUD_SCPSYS_PWR_RST_B, MTK_AUD_SCPSYS_PWR_RST_B);
    U32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON, MTK_AUD_SCPSYS_SRAM_PDN, 0u);
    for (polls = 0u; polls < 1000u; ++polls) {
      if ((R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON) & MTK_AUD_SCPSYS_SRAM_PDN_ACK) == 0u) {
        break;
      }
      DelayUs(ops, 10u);
    }
    if ((R32(ops, MTK_AUD_REG_SCPSYS, MTK_AUD_SCPSYS_AUDIO_PWR_CON) & MTK_AUD_SCPSYS_SRAM_PDN_ACK) != 0u) {
      return 0;
    }
  }
  /* Always release INFRACFG_AO Audio bus protection (ignore clear ack per mtk-scpsys) */
  W32(ops, MTK_AUD_REG_INFRACFG, MTK_AUD_INFRA_PROT2_CLR, MTK_AUD_INFRA_PROT2_AUDIO_BIT);

  /* 3. Pinmux I2C6 (GPIO142/143 = Mode 1), MTKAIF DL MOSI (GPIO169..172 = Mode 1)
   *    and MTKAIF UL MISO (GPIO173..176 = Mode 1, input dir, verified from 0.dts & pinctrl-mt6789.ko) */
  GpioSetMode(ops, MTK_AUD_GPIO_SCL6, 1u);
  GpioSetMode(ops, MTK_AUD_GPIO_SDA6, 1u);
  GpioSetMode(ops, MTK_AUD_GPIO_AUD_CLK_MOSI, 1u);
  GpioSetMode(ops, MTK_AUD_GPIO_AUD_SYNC_MOSI, 1u);
  GpioSetMode(ops, MTK_AUD_GPIO_AUD_DAT_MOSI0, 1u);
  GpioSetMode(ops, MTK_AUD_GPIO_AUD_DAT_MOSI1, 1u);
  {
    uint32_t miso_pins[4] = {
      MTK_AUD_GPIO_AUD_CLK_MISO,
      MTK_AUD_GPIO_AUD_SYNC_MISO,
      MTK_AUD_GPIO_AUD_DAT_MISO0,
      MTK_AUD_GPIO_AUD_DAT_MISO1
    };
    uint32_t i;
    for (i = 0u; i < 4u; ++i) {
      uint32_t pin = miso_pins[i];
      uint32_t dir_reg = MTK_AUD_GPIO_DIR_BASE + (pin / 32u) * 0x10u;
      U32(ops, MTK_AUD_REG_GPIO, dir_reg, 1u << (pin % 32u), 0u);
      GpioSetMode(ops, pin, 1u);
    }
  }

  /* 4. Configure analog speaker switch & external amp enable GPIOs
   *    GPIO15 = 0 (speaker path), GPIO53 = 0 (speaker path), GPIO49 = 1 (extamp power/en) */
  GpioSetOutput(ops, MTK_AUD_GPIO_AUHPR_SPK_SW, 0u);
  GpioSetOutput(ops, MTK_AUD_GPIO_USB_HP_SW, 0u);
  GpioSetOutput(ops, MTK_AUD_GPIO_EXTAMP_EN, 1u);
  return 1;
}

/* ==================== APLL + TOPCKGEN + I2C6 + AFE Clock Bring-Up ==================== */

static void EnableApll(const MTK_AUDIO_OPS *ops, uint8_t is_apll2, uint32_t target_hz) {
  uint32_t con0 = is_apll2 ? MTK_AUD_APMIXED_APLL2_CON0 : MTK_AUD_APMIXED_APLL1_CON0;
  uint32_t con1 = is_apll2 ? MTK_AUD_APMIXED_APLL2_CON1 : MTK_AUD_APMIXED_APLL1_CON1;
  uint32_t con2 = is_apll2 ? MTK_AUD_APMIXED_APLL2_CON2 : MTK_AUD_APMIXED_APLL1_CON2;
  uint32_t con4 = is_apll2 ? MTK_AUD_APMIXED_APLL2_CON4 : MTK_AUD_APMIXED_APLL1_CON4;
  uint32_t tun0 = is_apll2 ? MTK_AUD_APMIXED_APLL2_TUNER_CON0 : MTK_AUD_APMIXED_APLL1_TUNER_CON0;
  uint32_t tun_bit = is_apll2 ? MTK_AUD_APMIXED_APLL2_TUNER_EN : MTK_AUD_APMIXED_APLL1_TUNER_EN;
  uint32_t pcw = 0u, postdiv = 8u;

  MtkAw87391AudioCalcPllParams(target_hz, &pcw, &postdiv);

  /* Power on PLL (clk-pll.c mtk_pll_prepare + mtk_pll_set_rate_regs) */
  U32(ops, MTK_AUD_REG_APMIXED, con4, MTK_AUD_PLL_CON4_PWR_ON, MTK_AUD_PLL_CON4_PWR_ON);
  DelayUs(ops, 2u);
  U32(ops, MTK_AUD_REG_APMIXED, con4, MTK_AUD_PLL_CON4_ISO_EN, 0u);
  DelayUs(ops, 2u);

  /* Disable tuner while programming PCW/postdiv */
  U32(ops, MTK_AUD_REG_APMIXED, MTK_AUD_APMIXED_AP_PLL_CON3, tun_bit, 0u);

  U32(ops, MTK_AUD_REG_APMIXED, con1, MTK_AUD_PLL_CON1_PD_MASK,
      PostdivToField(postdiv) << MTK_AUD_PLL_CON1_PD_SHIFT);
  W32(ops, MTK_AUD_REG_APMIXED, con2, pcw);
  U32(ops, MTK_AUD_REG_APMIXED, con1, MTK_AUD_PLL_CON1_PCW_CHG, MTK_AUD_PLL_CON1_PCW_CHG);
  W32(ops, MTK_AUD_REG_APMIXED, tun0, pcw + 1u);

  U32(ops, MTK_AUD_REG_APMIXED, con0, MTK_AUD_PLL_CON0_EN, MTK_AUD_PLL_CON0_EN);
  U32(ops, MTK_AUD_REG_APMIXED, MTK_AUD_APMIXED_AP_PLL_CON3, tun_bit, tun_bit);
  DelayUs(ops, 30u);
}

/* Exact MT6789 clk-pll.c mtk_pll_unprepare for APLL1/APLL2 (flags=0, no RST_BAR):
 * 1. Clear tuner enable in AP_PLL_CON3
 * 2. Clear PLL EN in APLL{1,2}_CON0
 * 3. Assert ISO_EN in APLL{1,2}_CON4
 * 4. Clear PWR_ON in APLL{1,2}_CON4 */
static void DisableApll(const MTK_AUDIO_OPS *ops, uint8_t is_apll2) {
  uint32_t con0 = is_apll2 ? MTK_AUD_APMIXED_APLL2_CON0 : MTK_AUD_APMIXED_APLL1_CON0;
  uint32_t con4 = is_apll2 ? MTK_AUD_APMIXED_APLL2_CON4 : MTK_AUD_APMIXED_APLL1_CON4;
  uint32_t tun_bit = is_apll2 ? MTK_AUD_APMIXED_APLL2_TUNER_EN : MTK_AUD_APMIXED_APLL1_TUNER_EN;

  U32(ops, MTK_AUD_REG_APMIXED, MTK_AUD_APMIXED_AP_PLL_CON3, tun_bit, 0u);
  U32(ops, MTK_AUD_REG_APMIXED, con0, MTK_AUD_PLL_CON0_EN, 0u);
  U32(ops, MTK_AUD_REG_APMIXED, con4, MTK_AUD_PLL_CON4_ISO_EN, MTK_AUD_PLL_CON4_ISO_EN);
  U32(ops, MTK_AUD_REG_APMIXED, con4, MTK_AUD_PLL_CON4_PWR_ON, 0u);
}

int MtkAw87391AudioClocksInit(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint32_t sample_rate) {
  uint8_t use_apll2;
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;

  if (sample_rate == 0u) sample_rate = 48000u;
  st->sample_rate = sample_rate;
  use_apll2 = ((sample_rate % 8000u) == 0u) ? 1u : 0u;

  /* 1. Ungate IMP_IIC_WRAP_C leaf clock for I2C6 (bit 2, CLR 0xE04) */
  W32(ops, MTK_AUD_REG_IMPC, MTK_AUD_IMPC_AP_CLOCK_CLR, MTK_AUD_IMPC_I2C6_BIT);

  /* 2. Enable APMIXEDSYS APLL2 (196.608 MHz) or APLL1 (180.6336 MHz) */
  if (use_apll2) {
    EnableApll(ops, 1u, MTK_AUD_APLL2_TARGET_HZ);
  } else {
    EnableApll(ops, 0u, MTK_AUD_APLL1_TARGET_HZ);
  }

  /* 3. Configure TOPCKGEN audio muxes (mt6789-afe-clk.c) */
  TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_7_SET, MTK_AUD_TOP_CLK_CFG_7_CLR,
            MTK_AUD_TOP_AUDIO_PDN, MTK_AUD_TOP_AUDIO_MASK,
            0u << MTK_AUD_TOP_AUDIO_SHIFT, MTK_AUD_TOP_AUDIO_UPD1);
  TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_8_SET, MTK_AUD_TOP_CLK_CFG_8_CLR,
            MTK_AUD_TOP_AUD_INTBUS_PDN, MTK_AUD_TOP_AUD_INTBUS_MASK,
            0u << MTK_AUD_TOP_AUD_INTBUS_SHIFT, MTK_AUD_TOP_AUD_INTBUS_UPD1);
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_10_CLR, MTK_AUD_TOP_I2C_PDN);
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_UPDATE1, MTK_AUD_TOP_I2C_UPD1);

  /* audio_h_sel -> apll2_ck (parent 3) */
  TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_15_SET, MTK_AUD_TOP_CLK_CFG_15_CLR,
            MTK_AUD_TOP_AUDIO_H_PDN, MTK_AUD_TOP_AUDIO_H_MASK,
            3u << MTK_AUD_TOP_AUDIO_H_SHIFT, MTK_AUD_TOP_AUDIO_H_UPD1);

  if (use_apll2) {
    /* aud_2_sel -> apll2_ck (1); aud_engen2_sel -> apll2_d8 = 24.576 MHz (3) */
    TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_13_SET, MTK_AUD_TOP_CLK_CFG_13_CLR,
              MTK_AUD_TOP_AUD_2_PDN, MTK_AUD_TOP_AUD_2_MASK,
              1u << MTK_AUD_TOP_AUD_2_SHIFT, MTK_AUD_TOP_AUD_2_UPD1);
    TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_12_SET, MTK_AUD_TOP_CLK_CFG_12_CLR,
              MTK_AUD_TOP_AUD_ENGEN2_PDN, MTK_AUD_TOP_AUD_ENGEN2_MASK,
              3u << MTK_AUD_TOP_AUD_ENGEN2_SHIFT, MTK_AUD_TOP_AUD_ENGEN2_UPD1);
  } else {
    /* aud_1_sel -> apll1_ck (1); aud_engen1_sel -> apll1_d8 = 22.5792 MHz (3) */
    TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_13_SET, MTK_AUD_TOP_CLK_CFG_13_CLR,
              MTK_AUD_TOP_AUD_1_PDN, MTK_AUD_TOP_AUD_1_MASK,
              1u << MTK_AUD_TOP_AUD_1_SHIFT, MTK_AUD_TOP_AUD_1_UPD1);
    TopMuxSet(ops, MTK_AUD_TOP_CLK_CFG_12_SET, MTK_AUD_TOP_CLK_CFG_12_CLR,
              MTK_AUD_TOP_AUD_ENGEN1_PDN, MTK_AUD_TOP_AUD_ENGEN1_MASK,
              3u << MTK_AUD_TOP_AUD_ENGEN1_SHIFT, MTK_AUD_TOP_AUD_ENGEN1_UPD1);
  }

  /* 4. Ungate AFE internal AUDIO_TOP_CON0 clocks (active-low: 0 = ON) */
  if (use_apll2) {
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUDIO_TOP_CON0,
        MTK_AUD_AFE_TOP_CON0_PDN_AFE | MTK_AUD_AFE_TOP_CON0_PDN_24M |
        MTK_AUD_AFE_TOP_CON0_PDN_APLL2_TUN | MTK_AUD_AFE_TOP_CON0_PDN_ADC |
        MTK_AUD_AFE_TOP_CON0_PDN_DAC | MTK_AUD_AFE_TOP_CON0_PDN_DAC_PREDIS |
        MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT,
        MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_APLL2_TUNER_CFG, 0x0000FFF7u, MTK_AUD_AFE_APLL2_TUNER_VAL);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_APLL2_TUNER_CFG, 0x1u, 0x1u);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_HD_ENGEN_ENABLE,
        MTK_AUD_AFE_HD_ENGEN_24M_ON, MTK_AUD_AFE_HD_ENGEN_24M_ON);
  } else {
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUDIO_TOP_CON0,
        MTK_AUD_AFE_TOP_CON0_PDN_AFE | MTK_AUD_AFE_TOP_CON0_PDN_22M |
        MTK_AUD_AFE_TOP_CON0_PDN_APLL1_TUN | MTK_AUD_AFE_TOP_CON0_PDN_ADC |
        MTK_AUD_AFE_TOP_CON0_PDN_DAC | MTK_AUD_AFE_TOP_CON0_PDN_DAC_PREDIS |
        MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT,
        MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_APLL1_TUNER_CFG, 0x0000FFF7u, MTK_AUD_AFE_APLL1_TUNER_VAL);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_APLL1_TUNER_CFG, 0x1u, 0x1u);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_HD_ENGEN_ENABLE,
        MTK_AUD_AFE_HD_ENGEN_22M_ON, MTK_AUD_AFE_HD_ENGEN_22M_ON);
  }
  return 1;
}

int MtkAw87391AudioClocksDisable(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;
  /* Never gate AFE/APLL clocks while playback or capture DMA is still active. */
  if (st->afe_running || st->afe_ul_running) return 0;

  /* 1. Turn off AFE master, HD clock engines, and AFE-side APLL tuners. */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DAC_CON0, MTK_AUD_AFE_DAC_CON0_AFE_ON, 0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_HD_ENGEN_ENABLE,
      MTK_AUD_AFE_HD_ENGEN_22M_ON | MTK_AUD_AFE_HD_ENGEN_24M_ON, 0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_APLL1_TUNER_CFG, 0x1u, 0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_APLL2_TUNER_CFG, 0x1u, 0u);

  /* 2. Power down AFE internal functional clocks (active-high PDN bits in AUDIO_TOP_CON0). */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUDIO_TOP_CON0,
      MTK_AUD_AFE_TOP_CON0_PDN_AFE | MTK_AUD_AFE_TOP_CON0_PDN_22M |
      MTK_AUD_AFE_TOP_CON0_PDN_24M | MTK_AUD_AFE_TOP_CON0_PDN_APLL1_TUN |
      MTK_AUD_AFE_TOP_CON0_PDN_APLL2_TUN | MTK_AUD_AFE_TOP_CON0_PDN_ADC |
      MTK_AUD_AFE_TOP_CON0_PDN_DAC | MTK_AUD_AFE_TOP_CON0_PDN_DAC_PREDIS,
      MTK_AUD_AFE_TOP_CON0_PDN_AFE | MTK_AUD_AFE_TOP_CON0_PDN_22M |
      MTK_AUD_AFE_TOP_CON0_PDN_24M | MTK_AUD_AFE_TOP_CON0_PDN_APLL1_TUN |
      MTK_AUD_AFE_TOP_CON0_PDN_APLL2_TUN | MTK_AUD_AFE_TOP_CON0_PDN_ADC |
      MTK_AUD_AFE_TOP_CON0_PDN_DAC | MTK_AUD_AFE_TOP_CON0_PDN_DAC_PREDIS);

  /* 3. Gate TOPCKGEN APLL-sourced audio muxes (audio_h, aud_1/2, aud_engen1/2).
   *    CRITICAL: Never touch CLK_CFG_10 (I2C_PDN) or IMP_IIC_WRAP_C (I2C6) so the
   *    AW35615 Type-C CC/DRP proxy stays operational while Audio is in D3. Also keep
   *    CLK_CFG_7 (audio_sel) & CLK_CFG_8 (aud_intbus_sel) on 26 MHz XO so any later
   *    AFE register read can never trigger an AXI bus hang / ARM64 SError. */
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_15_SET, MTK_AUD_TOP_AUDIO_H_PDN);
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_13_SET,
      MTK_AUD_TOP_AUD_1_PDN | MTK_AUD_TOP_AUD_2_PDN);
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_12_SET,
      MTK_AUD_TOP_AUD_ENGEN1_PDN | MTK_AUD_TOP_AUD_ENGEN2_PDN);
  W32(ops, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_UPDATE1,
      MTK_AUD_TOP_AUDIO_H_UPD1 | MTK_AUD_TOP_AUD_1_UPD1 | MTK_AUD_TOP_AUD_2_UPD1 |
      MTK_AUD_TOP_AUD_ENGEN1_UPD1 | MTK_AUD_TOP_AUD_ENGEN2_UPD1);

  /* 4. Power down APMIXEDSYS APLL1 (180.6336 MHz) & APLL2 (196.608 MHz). */
  DisableApll(ops, 0u);
  DisableApll(ops, 1u);
  return 1;
}

/* ==================== MT6983-Compatible I2C6 PIO (0x1101A000) ==================== */

typedef struct {
  uint16_t mask;
  uint16_t ctrl;
  uint16_t addr;
  uint16_t wlen;
  uint16_t rlen;
  uint16_t xact;
} I2C6_SAVED;

static int I2c6SaveAndPrepare(const MTK_AUDIO_OPS *ops, I2C6_SAVED *s) {
  if (ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_START) != 0u) return 0;
  s->mask = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_MASK);
  s->ctrl = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_CONTROL);
  s->addr = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_SLAVE_ADDR1);
  s->wlen = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_WRITE_LEN);
  s->rlen = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_READ_LEN);
  s->xact = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_TRANSACTIONS);

  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_MASK,
                    (uint16_t)(s->mask & (uint16_t)~MTK_AUD_I2C_IRQ_BITS));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS, MTK_AUD_I2C_IRQ_BITS);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_FIFO_CLEAR, 1u);
  if ((ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS) & MTK_AUD_I2C_IRQ_BITS) != 0u) {
    ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_MASK, s->mask);
    return 0;
  }
  return 1;
}

static int I2c6Restore(const MTK_AUDIO_OPS *ops, const I2C6_SAVED *s) {
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_FIFO_CLEAR, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS, MTK_AUD_I2C_IRQ_BITS);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_SLAVE_ADDR1, s->addr);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_WRITE_LEN, s->wlen);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_READ_LEN, s->rlen);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_TRANSACTIONS, s->xact);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_CONTROL, s->ctrl);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_MASK, s->mask);
  return ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_START) == 0u &&
         (ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS) & MTK_AUD_I2C_IRQ_BITS) == 0u;
}

int MtkAw87391AudioI2c6ReadReg(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                        uint8_t addr7, uint8_t reg, uint8_t *out) {
  I2C6_SAVED s;
  uint32_t polls = 2000u;
  if (!ops || !out) return 0;
  /* Strict address allowlist: only dual AW87559 smart PAs (0x58 & 0x59) */
  if (addr7 != AW87559_ADDR_LEFT && addr7 != AW87559_ADDR_RIGHT) return 0;

  if (ops->i2c6_read8) {
    if (!ops->i2c6_read8(ops->ctx, addr7, reg, out)) {
      if (st) st->i2c6_err_count++;
      return 0;
    }
    return 1;
  }
  if (!ops->mmio_read16 || !ops->mmio_write16 || !ops->mmio_read8 || !ops->mmio_write8) return 0;
  if (!I2c6SaveAndPrepare(ops, &s)) {
    if (st) st->i2c6_err_count++;
    return 0;
  }

  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_CONTROL,
                    (uint16_t)((s.ctrl & (uint16_t)~MTK_AUD_I2C_CTRL_XFER_MASK) | MTK_AUD_I2C_DIR_RESTART));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_SLAVE_ADDR1, (uint16_t)((uint16_t)addr7 << 1));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_FIFO_CLEAR, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_WRITE_LEN, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_READ_LEN, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_TRANSACTIONS, 2u);
  ops->mmio_write8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA, reg);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_START, 1u);

  while (polls--) {
    uint16_t sta = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS);
    if (sta & MTK_AUD_I2C_ERROR_BITS) {
      (void)I2c6Restore(ops, &s);
      if (st) st->i2c6_err_count++;
      return 0;
    }
    if (sta & MTK_AUD_I2C_DONE_BIT) {
      uint8_t val = ops->mmio_read8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA);
      (void)I2c6Restore(ops, &s);
      *out = val;
      return 1;
    }
    DelayUs(ops, 10u);
  }
  (void)I2c6Restore(ops, &s);
  if (st) st->i2c6_err_count++;
  return 0;
}

int MtkAw87391AudioI2c6WriteReg(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                         uint8_t addr7, uint8_t reg, uint8_t val) {
  I2C6_SAVED s;
  uint32_t polls = 2000u;
  if (!ops) return 0;
  if (addr7 != AW87559_ADDR_LEFT && addr7 != AW87559_ADDR_RIGHT) return 0;

  if (ops->i2c6_write8) {
    if (!ops->i2c6_write8(ops->ctx, addr7, reg, val)) {
      if (st) st->i2c6_err_count++;
      return 0;
    }
    return 1;
  }
  if (!ops->mmio_read16 || !ops->mmio_write16 || !ops->mmio_write8) return 0;
  if (!I2c6SaveAndPrepare(ops, &s)) {
    if (st) st->i2c6_err_count++;
    return 0;
  }

  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_CONTROL,
                    (uint16_t)(s.ctrl & (uint16_t)~MTK_AUD_I2C_CTRL_XFER_MASK));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_SLAVE_ADDR1, (uint16_t)((uint16_t)addr7 << 1));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_FIFO_CLEAR, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_WRITE_LEN, 2u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_TRANSACTIONS, 1u);
  ops->mmio_write8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA, reg);
  ops->mmio_write8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA, val);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_START, 1u);

  while (polls--) {
    uint16_t sta = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS);
    if (sta & MTK_AUD_I2C_ERROR_BITS) {
      (void)I2c6Restore(ops, &s);
      if (st) st->i2c6_err_count++;
      return 0;
    }
    if (sta & MTK_AUD_I2C_DONE_BIT) {
      (void)I2c6Restore(ops, &s);
      return 1;
    }
    DelayUs(ops, 10u);
  }
  (void)I2c6Restore(ops, &s);
  if (st) st->i2c6_err_count++;
  return 0;
}

/* Strictly allowlisted AW35615 Type-C CC controller (I2C6 7-bit 0x22 only) */
#define AW35615_I2C6_ADDR7 0x22u

int MtkAw87391AudioI2c6Aw35615Read(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                   uint8_t reg, uint8_t *out, uint8_t len) {
  I2C6_SAVED s;
  uint32_t polls = 2000u;
  uint8_t i;
  if (!ops || !out || len == 0u || len > 7u) return 0;
  if (!ops->mmio_read16 || !ops->mmio_write16 || !ops->mmio_read8 || !ops->mmio_write8) return 0;

  /* Ensure IMP_IIC_WRAP_C I2C6 leaf clock is ungated before PIO transfer */
  if (ops->mmio_write32) {
    W32(ops, MTK_AUD_REG_IMPC, MTK_AUD_IMPC_AP_CLOCK_CLR, MTK_AUD_IMPC_I2C6_BIT);
  }
  if (!I2c6SaveAndPrepare(ops, &s)) {
    if (st) st->i2c6_err_count++;
    return 0;
  }

  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_CONTROL,
                    (uint16_t)((s.ctrl & (uint16_t)~MTK_AUD_I2C_CTRL_XFER_MASK) | MTK_AUD_I2C_DIR_RESTART));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_SLAVE_ADDR1, (uint16_t)((uint16_t)AW35615_I2C6_ADDR7 << 1));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_FIFO_CLEAR, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_WRITE_LEN, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_READ_LEN, (uint16_t)len);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_TRANSACTIONS, 2u);
  ops->mmio_write8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA, reg);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_START, 1u);

  while (polls--) {
    uint16_t sta = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS);
    if (sta & MTK_AUD_I2C_ERROR_BITS) {
      (void)I2c6Restore(ops, &s);
      if (st) st->i2c6_err_count++;
      return 0;
    }
    if (sta & MTK_AUD_I2C_DONE_BIT) {
      for (i = 0u; i < len; ++i) {
        out[i] = ops->mmio_read8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA);
      }
      (void)I2c6Restore(ops, &s);
      return 1;
    }
    DelayUs(ops, 10u);
  }
  (void)I2c6Restore(ops, &s);
  if (st) st->i2c6_err_count++;
  return 0;
}

int MtkAw87391AudioI2c6Aw35615Write(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                    uint8_t reg, const uint8_t *data, uint8_t len) {
  I2C6_SAVED s;
  uint32_t polls = 2000u;
  uint8_t i;
  if (!ops || !data || len == 0u || len > 7u) return 0;
  if (!ops->mmio_read16 || !ops->mmio_write16 || !ops->mmio_write8) return 0;

  if (ops->mmio_write32) {
    W32(ops, MTK_AUD_REG_IMPC, MTK_AUD_IMPC_AP_CLOCK_CLR, MTK_AUD_IMPC_I2C6_BIT);
  }
  if (!I2c6SaveAndPrepare(ops, &s)) {
    if (st) st->i2c6_err_count++;
    return 0;
  }

  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_CONTROL,
                    (uint16_t)(s.ctrl & (uint16_t)~MTK_AUD_I2C_CTRL_XFER_MASK));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_SLAVE_ADDR1, (uint16_t)((uint16_t)AW35615_I2C6_ADDR7 << 1));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_FIFO_CLEAR, 1u);
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_WRITE_LEN, (uint16_t)(len + 1u));
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_TRANSACTIONS, 1u);
  ops->mmio_write8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA, reg);
  for (i = 0u; i < len; ++i) {
    ops->mmio_write8(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_DATA, data[i]);
  }
  ops->mmio_write16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_START, 1u);

  while (polls--) {
    uint16_t sta = ops->mmio_read16(ops->ctx, MTK_AUD_REG_I2C6, MTK_AUD_I2C_IRQ_STATUS);
    if (sta & MTK_AUD_I2C_ERROR_BITS) {
      (void)I2c6Restore(ops, &s);
      if (st) st->i2c6_err_count++;
      return 0;
    }
    if (sta & MTK_AUD_I2C_DONE_BIT) {
      (void)I2c6Restore(ops, &s);
      return 1;
    }
    DelayUs(ops, 10u);
  }
  (void)I2c6Restore(ops, &s);
  if (st) st->i2c6_err_count++;
  return 0;
}

/* ==================== Dual Awinic Smart PAs (AW87559 0x5A / AW87391 0xC1) ==================== */

static int IsSupportedAmpChipId(uint8_t id) {
  return (id == AW87559_EXPECT_CHIPID || id == AW87391_EXPECT_CHIPID) ? 1 : 0;
}

int MtkAw87391AudioAmpsProbe(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  uint8_t id_l = 0u, id_r = 0u;
  if (!ops || !st) return 0;

  st->amp_left_present = 0u;
  st->amp_right_present = 0u;
  st->amp_left_id = 0u;
  st->amp_right_id = 0u;

  if (MtkAw87391AudioI2c6ReadReg(ops, st, AW87559_ADDR_LEFT, AW87559_REG_CHIPID, &id_l)) {
    st->amp_left_id = id_l;
    if (IsSupportedAmpChipId(id_l)) st->amp_left_present = 1u;
  }
  if (MtkAw87391AudioI2c6ReadReg(ops, st, AW87559_ADDR_RIGHT, AW87559_REG_CHIPID, &id_r)) {
    st->amp_right_id = id_r;
    if (IsSupportedAmpChipId(id_r)) st->amp_right_present = 1u;
  }
  return (st->amp_left_present || st->amp_right_present) ? 1 : 0;
}

static int Aw87xxxApplyMusicOne(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                uint8_t addr7, uint8_t chip_id) {
  uint32_t i;
  if (chip_id == AW87391_EXPECT_CHIPID) {
    /* AW87391/AW87392 (PID 0xC1, verified live on MT6789 I2C6 0x58 & 0x59):
     * Soft reset -> safe CP OVP (7.5V) & speaker gain (18 dB) -> SYSCTRL SPK ON */
    uint8_t cp = 0u, pag = 0u;
    if (!MtkAw87391AudioI2c6WriteReg(ops, st, addr7, AW87559_REG_CHIPID, AW87XXX_SOFTRST_VAL)) {
      return 0;
    }
    DelayUs(ops, 2000u);
    (void)MtkAw87391AudioI2c6ReadReg(ops, st, addr7, AW87391_REG_CP, &cp);
    (void)MtkAw87391AudioI2c6ReadReg(ops, st, addr7, AW87391_REG_PAG, &pag);
    if (!MtkAw87391AudioI2c6WriteReg(ops, st, addr7, AW87391_REG_CP,
                              (uint8_t)((cp & 0xF0u) | 0x04u))) {
      return 0;
    }
    if (!MtkAw87391AudioI2c6WriteReg(ops, st, addr7, AW87391_REG_PAG,
                              (uint8_t)((pag & 0xF8u) | 0x02u))) {
      return 0;
    }
    if (!MtkAw87391AudioI2c6WriteReg(ops, st, addr7, AW87559_REG_SYSCTRL,
                              AW87391_SYSCTRL_SPK_ON)) {
      return 0;
    }
    DelayUs(ops, 2000u);
    return 1;
  }

  for (i = 0u; i < AW87559_MUSIC_PAIR_COUNT; ++i) {
    uint8_t reg = gAw87391MusicProfile[i].reg;
    uint8_t val = gAw87391MusicProfile[i].val;
    if (reg == AW87559_REG_DELAY_OPCODE) {
      DelayUs(ops, (uint32_t)val * 1000u);
    } else {
      if (!MtkAw87391AudioI2c6WriteReg(ops, st, addr7, reg, val)) return 0;
    }
  }
  return 1;
}

int MtkAw87391AudioAmpsEnableMusic(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  int ok_l = 0, ok_r = 0;
  if (!ops || !st) return 0;
  if (st->has_scpsys_infra_gpio) {
    GpioSetOutput(ops, MTK_AUD_GPIO_AUHPR_SPK_SW, 0u);
    GpioSetOutput(ops, MTK_AUD_GPIO_USB_HP_SW, 0u);
    GpioSetOutput(ops, MTK_AUD_GPIO_EXTAMP_EN, 1u);
    DelayUs(ops, 1000u);
  }
  if (!st->amp_left_present && !st->amp_right_present) {
    (void)MtkAw87391AudioAmpsProbe(ops, st);
  }
  if (st->amp_left_present) {
    ok_l = Aw87xxxApplyMusicOne(ops, st, AW87559_ADDR_LEFT, st->amp_left_id);
  }
  if (st->amp_right_present) {
    ok_r = Aw87xxxApplyMusicOne(ops, st, AW87559_ADDR_RIGHT, st->amp_right_id);
  }
  st->amps_enabled = (ok_l || ok_r) ? 1u : 0u;
  return st->amps_enabled ? 1 : 0;
}

int MtkAw87391AudioAmpsDisable(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  int ok = 1;
  if (!ops || !st) return 0;
  if (st->amp_left_present) {
    if (!MtkAw87391AudioI2c6WriteReg(ops, st, AW87559_ADDR_LEFT, AW87559_REG_SYSCTRL, 0x00u)) {
      ok = 0;
    }
  }
  if (st->amp_right_present) {
    if (!MtkAw87391AudioI2c6WriteReg(ops, st, AW87559_ADDR_RIGHT, AW87559_REG_SYSCTRL, 0x00u)) {
      ok = 0;
    }
  }
  st->amps_enabled = 0u;
  return ok;
}

/* ==================== MT6366 PMIC Codec (mt6358.c exact) ==================== */

static int Mt6366HpPullDown(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t enable) {
  int i;
  if (enable) {
    for (i = 0; i <= 6; ++i) {
      if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON4, 0x0007u, (uint16_t)i)) return 0;
      DelayUs(ops, 600u);
    }
  } else {
    for (i = 6; i >= 1; --i) {
      if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON4, 0x0007u, (uint16_t)i)) return 0;
      DelayUs(ops, 600u);
    }
  }
  return 1;
}

static int Mt6366HpMainOutputRamp(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t up) {
  uint16_t i;
  for (i = 0u; i <= 7u; ++i) {
    uint16_t stage = up ? i : (uint16_t)(7u - i);
    if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x0007u << 8, (uint16_t)(stage << 8))) return 0;
    if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x0007u << 11, (uint16_t)(stage << 11))) return 0;
    DelayUs(ops, 100u);
  }
  return 1;
}

static int Mt6366HpAuxFbRamp(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t up) {
  uint16_t i;
  for (i = 0u; i <= 15u; ++i) {
    uint16_t stage = up ? i : (uint16_t)(15u - i);
    if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0x000Fu << 12, (uint16_t)(stage << 12))) return 0;
    DelayUs(ops, 100u);
  }
  return 1;
}

static int Mt6366HeadsetVolRamp(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                uint8_t from, uint8_t to) {
  int cur = (int)from;
  int dst = (int)to;
  int step = (dst >= cur) ? 1 : -1;
  while (1) {
    if ((cur <= (int)MT6366_DL_GAIN_N10DB) || (cur == (int)MT6366_DL_GAIN_MUTE)) {
      if (!PmicUpdate(ops, st, MT6366_ZCD_CON2, MT6366_DL_GAIN_REG_MASK,
                      MT6366_PACK_ZCD_GAIN((uint8_t)cur))) {
        return 0;
      }
      DelayUs(ops, 200u);
    }
    if (cur == dst) break;
    cur += step;
  }
  return 1;
}

static uint8_t ClampZcdGain(uint8_t idx) {
  if (idx == MT6366_DL_GAIN_MUTE) return MT6366_DL_GAIN_MUTE;
  if (idx > MT6366_DL_GAIN_N10DB) return MT6366_DL_GAIN_N10DB;
  return idx;
}

int MtkAw87391AudioCodecEnableDualSpk(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t gain_idx) {
  uint8_t g = ClampZcdGain(gain_idx);
  uint16_t zcd_n10 = MT6366_PACK_ZCD_GAIN(MT6366_DL_GAIN_N10DB);
  uint16_t zcd_target = MT6366_PACK_ZCD_GAIN(g);
  if (!ops || !st) return 0;

  /* 1. Playback MTKAIF MOSI GPIOs on PMIC (playback_gpio_set, mt6358.c:100) */
  if (!PmicUpdate(ops, st, MT6366_GPIO_MODE2_CLR, 0x01F8u, 0x01F8u)) return 0;
  if (!PmicWrite(ops, st, MT6366_GPIO_MODE2_SET, 0x0249u)) return 0;
  if (!PmicWrite(ops, st, MT6366_GPIO_MODE2, 0x0249u)) return 0;

  /* 2. Digital audio clocks & global bias (mt6358.c:6131-6169) */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON13, 1u << 4, 0u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_DCXO_CW14, 1u << 13, 1u << 13)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON6, 0x0003u, 0x0001u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUD_TOP_CKPDN_CON0, 0x0066u, 0x0000u)) return 0;
  DelayUs(ops, 250u);
  if (!PmicUpdate(ops, st, MT6366_AUDIO_TOP_CON0, 0x00C5u, 0x0000u)) return 0;
  DelayUs(ops, 250u);

  /* 3. SDM audio FIFO & scrambler + PMIC AFE DL enable */
  if (!PmicWrite(ops, st, MT6366_AFUNC_AUD_CON2, 0x0006u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFUNC_AUD_CON0, 0xCFA1u)) return 0; /* dual_spk invert L */
  if (!PmicWrite(ops, st, MT6366_AFUNC_AUD_CON2, 0x0003u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFUNC_AUD_CON2, 0x000Bu)) return 0;

  if (!PmicUpdate(ops, st, MT6366_AFE_UL_DL_CON0, 0x4001u, 0x0001u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFE_DL_SRC2_CON0_L, 0x0001u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFE_TOP_CON0, 0x0000u)) return 0;

  /* 4. Dual-speaker analog stage (mtk_hp_dual_spk_enable, mt6358.c:1626-1797) */
  if (!Mt6366HpPullDown(ops, st, 1u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON4, 1u << 6, 1u << 6)) return 0;

  /* HPL input mux = LOL (1 << 8) */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x0003u << 8, 0x0001u << 8)) return 0;
  /* Disable HP & LO short-circuit protection */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0xF0FFu, 0x3000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 1u << 4, 1u << 4)) return 0;

  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON2, 0xC000u)) return 0;
  if (!PmicWrite(ops, st, MT6366_ZCD_CON2, zcd_n10)) return 0;
  if (!PmicWrite(ops, st, MT6366_ZCD_CON1, zcd_n10)) return 0;

  /* Charge pump (NCP 604 kHz) + cap-less LDOs (1.5V) + NV (-1.2V) */
  if (!PmicWrite(ops, st, MT6366_AUDNCP_CLKDIV_CON1, 0x0001u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDNCP_CLKDIV_CON2, 0x002Cu)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDNCP_CLKDIV_CON0, 0x0001u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDNCP_CLKDIV_CON4, 0x0002u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDNCP_CLKDIV_CON3, 0x0000u)) return 0;
  DelayUs(ops, 250u);

  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON14, 0x1055u, 0x1055u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON15, 0x0001u)) return 0;
  DelayUs(ops, 100u);

  /* Disable ZCD */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON11, 0x0007u, 0x0004u)) return 0;
  if (!PmicWrite(ops, st, MT6366_ZCD_CON0, 0x0000u)) return 0;

  /* IBIST & bias currents */
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON12, 0x0055u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON11, 0x4900u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON12, 0x0055u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON2, 0xC033u)) return 0;

  /* LO + HS drivers */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 1u << 8, 1u << 8)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON6, 0x0090u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 1u << 1, 1u << 1)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 1u << 0, 1u << 0)) return 0;
  if (!PmicWrite(ops, st, MT6366_ZCD_CON1, zcd_n10)) return 0;

  /* HS output stage 4x for stereo lineout */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON10, 0xFF00u, 0x3000u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON6, 0x0092u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON6, 0x0093u)) return 0;
  if (!PmicWrite(ops, st, MT6366_ZCD_CON3, (uint16_t)g)) return 0;

  /* HPL MUX -> LOL (3<<8), HPR MUX -> HS (1<<10) */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x0003u << 8, 0x0003u << 8)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x0003u << 10, 0x0001u << 10)) return 0;

  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x000Cu)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x003Cu)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0xFF00u, 0x0C00u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x00F0u, 0x00C0u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x00F0u, 0x00F0u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x00FCu)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0xFF00u, 0x0E00u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0xFF00u, 0x0200u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON10, 0x0000u)) return 0;

  /* Enable LO main output buffer & apply LOL gain */
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON7, 0x0110u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON7, 0x0112u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON7, 0x0113u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_ZCD_CON1, MT6366_DL_GAIN_REG_MASK, zcd_target)) return 0;

  /* Enable HP main output stage & pop-free ramp */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x00FFu)) return 0;
  if (!Mt6366HpMainOutputRamp(ops, st, 1u)) return 0;
  if (!Mt6366HpAuxFbRamp(ops, st, 1u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x00CFu)) return 0;
  if (!Mt6366HeadsetVolRamp(ops, st, MT6366_DL_GAIN_N10DB, g)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x00C3u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x0003u)) return 0;
  DelayUs(ops, 1000u);

  /* Enable AUD_CLK + Audio DAC + low-noise mode */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON13, 0x0001u, 0x0001u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x000Fu, 0x000Fu)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0x0001u, 0x0001u)) return 0;
  DelayUs(ops, 100u);

  /* Route DAC R -> LOL, DAC L -> HS */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 0x0003u << 2, 0x0001u << 2)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON6, 0x0003u << 2, 0x0002u << 2)) return 0;

  if (!Mt6366HpPullDown(ops, st, 0u)) return 0;

  st->zcd_gain_idx = g;
  st->codec_enabled = 1u;
  return 1;
}

int MtkAw87391AudioCodecDisableDualSpk(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  uint16_t zcd_n10 = MT6366_PACK_ZCD_GAIN(MT6366_DL_GAIN_N10DB);
  uint16_t zcd_mute = MT6366_PACK_ZCD_GAIN(MT6366_DL_GAIN_MUTE);
  if (!ops || !st) return 0;

  (void)Mt6366HpPullDown(ops, st, 1u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x000Fu << 8, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 0x0003u << 2, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON6, 0x0003u << 2, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0x0001u, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON0, 0x000Fu, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON13, 0x0001u, 0u);

  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON1, 0x3FC3u);
  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON1, 0x3FCFu);
  (void)Mt6366HeadsetVolRamp(ops, st, st->zcd_gain_idx, MT6366_DL_GAIN_N10DB);
  (void)PmicWrite(ops, st, MT6366_ZCD_CON1, zcd_n10);

  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0xFF00u, 0xF200u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x00FFu, 0x00FFu);
  (void)Mt6366HpAuxFbRamp(ops, st, 0u);
  (void)Mt6366HpMainOutputRamp(ops, st, 0u);

  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x0003u, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0x0F00u, 0x0E00u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON9, 0x0F00u, 0x0C00u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON1, 0x0003u << 6, 0u);
  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON0, 0x30C0u);
  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON0, 0x3000u);
  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON9, 0x0000u);
  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON1, 0x000Cu);
  (void)PmicWrite(ops, st, MT6366_AUDDEC_ANA_CON1, 0x0000u);

  (void)PmicWrite(ops, st, MT6366_ZCD_CON1, zcd_mute);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 0x0001u, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON7, 1u << 1, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON12, 1u << 8, 1u << 8);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON15, 0x0001u, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON14, 0x1055u, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDNCP_CLKDIV_CON3, 0x0001u, 0x0001u);

  (void)PmicWrite(ops, st, MT6366_ZCD_CON2, zcd_mute);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON2, 1u << 14, 0u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON4, 1u << 6, 0u);
  (void)Mt6366HpPullDown(ops, st, 0u);

  /* Disable PMIC digital DL & scrambler (keep AFE_UL_DL_CON0 on if Mic UL is active) */
  (void)PmicWrite(ops, st, MT6366_AFE_DL_SRC2_CON0_L, 0x0000u);
  if (!st->mic_codec_enabled) {
    (void)PmicUpdate(ops, st, MT6366_AFE_UL_DL_CON0, 0x0001u, 0u);
  }
  (void)PmicWrite(ops, st, MT6366_AFUNC_AUD_CON2, 0x0000u);
  (void)PmicWrite(ops, st, MT6366_AFUNC_AUD_CON0, 0xCBA0u);

  st->codec_enabled = 0u;
  return 1;
}

/* ==================== MT6366 Dual Analog MEMS Microphone (snd-soc-mt6366.ko) ==================== */

static uint8_t ClampMicPgaGain(uint8_t idx) {
  return (idx > MT6366_MIC_PGA_GAIN_24DB) ? MT6366_MIC_PGA_GAIN_24DB : idx;
}

int MtkAw87391AudioCodecEnableMic(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t pga_gain_idx) {
  uint8_t g = ClampMicPgaGain(pga_gain_idx);
  uint16_t sat = 0u;
  if (!ops || !st) return 0;

  /* 1. Capture MTKAIF MISO GPIOs on PMIC (mt_aif_out_event enable) */
  if (!PmicWrite(ops, st, MT6366_GPIO_MODE3_CLR, 0xFFFFu)) return 0;
  if (!PmicWrite(ops, st, MT6366_GPIO_MODE3_SET, 0x0249u)) return 0;
  if (!PmicWrite(ops, st, MT6366_GPIO_MODE3, 0x0249u)) return 0;

  /* 2. Global audio clocks & bias (shared with DL; safe to re-assert) */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON13, 1u << 4, 0u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_DCXO_CW14, 1u << 13, 1u << 13)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON6, 0x0003u, 0x0001u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUD_TOP_CKPDN_CON0, 0x0066u, 0x0000u)) return 0;
  DelayUs(ops, 250u);
  if (!PmicUpdate(ops, st, MT6366_AUDIO_TOP_CON0, 0x00C5u, 0x0000u)) return 0;
  DelayUs(ops, 250u);
  if (!PmicUpdate(ops, st, MT6366_AFE_UL_DL_CON0, 0x4001u, 0x0001u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFE_TOP_CON0, 0x0000u)) return 0;

  /* 2b. Ensure DCC chopper clock stays OFF for stock ACC mode (0.dts mediatek,mic-type=1;
   *     snd-soc-mt6366.ko mt6358_amic_enable only enables DCCLK for mic-type 3..5 DCC modes). */
  if (!PmicWrite(ops, st, MT6366_AFE_DCCLK_CFG0, 0x2062u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON11, 0x0400u, 0x0400u)) return 0;

  /* 3. ADC power supply (mt_adc_supply_event: disjoint bits 0x2500 on AUDDEC_ANA_CON14) */
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON13, 0x0020u, 0x0020u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AUDENC_ANA_CON3, 0x0000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON14, 0x2500u, 0x0100u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON14, 0x2500u, 0x2500u)) return 0;

  /* 4. MICBIAS0 enable (powers Main Mic AIN0 & Sub Mic AIN2, mt6358_amic_enable) */
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON9, 0xFF00u, 0x0000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON9, 0x00FFu, 0x0021u)) return 0;

  /* 5. Left PGA/ADC = AIN0 (Main Mic), Right PGA/ADC = AIN2 (Sub Mic), ACC mode (0.dts mic-type=1)
   *    Verbatim snd-soc-mt6366.ko mt6358_codec_probe + mt6358_amic_enable:
   *    mic-type=1 (ACC) MUST keep DCCEN (bit 1) = 0 and DCC precharge (bit 2) = 0! */
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x0002u, 0x0000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x0002u, 0x0000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x0700u, (uint16_t)((uint16_t)g << 8))) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x0700u, (uint16_t)((uint16_t)g << 8))) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0xF8FDu, 0x0000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0xF8FDu, 0x0000u)) return 0;

  /* Select AIN0 (1) on Left PGA, AIN2 (3) on Right PGA (audio_device.xml builtin_Mic_DualMic) */
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x00C0u, (uint16_t)(MT6366_PGA_MUX_AIN0 << 6))) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x00C0u, (uint16_t)(MT6366_PGA_MUX_AIN2 << 6))) return 0;
  /* Enable PGA L/R & ADC L/R clock + analog power */
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x0001u, 0x0001u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x0001u, 0x0001u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x6000u, 0x4000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x6000u, 0x4000u)) return 0;
  DelayUs(ops, 1050u);
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x1000u, 0x1000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x1000u, 0x1000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON3, 0x1000u, 0x0000u)) return 0;

  /* Saturation check & recovery on AUDENC_ANA_CON12 (exact mt6358_amic_enable) */
  DelayUs(ops, 520u);
  if (PmicRead(ops, st, MT6366_AUDENC_ANA_CON12, &sat)) {
    uint16_t lsat = sat & 0x001Fu;
    uint16_t rsat = (sat >> 8) & 0x001Fu;
    if (lsat == 0u || lsat == 0x1Fu || rsat == 0u || rsat == 0x1Fu) {
      (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x1000u, 0x0000u);
      (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x1000u, 0x0000u);
      DelayUs(ops, 100u);
      (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x1000u, 0x1000u);
      (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x1000u, 0x1000u);
      DelayUs(ops, 500u);
    }
  }

  /* 6. PMIC MTKAIF Protocol 1 TX + UL SRC enable */
  if (!PmicWrite(ops, st, MT6366_AFE_MTKAIF_CFG0, 0x0000u)) return 0;
  if (!PmicUpdate(ops, st, MT6366_AFE_MTKAIF_TX_CFG, 0xFF00u, 0x3100u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFE_UL_SRC_CON0_H, 0x0000u)) return 0;
  if (!PmicWrite(ops, st, MT6366_AFE_UL_SRC_CON0_L, 0x0001u)) return 0;

  st->mic_pga_gain_idx = g;
  st->mic_codec_enabled = 1u;
  return 1;
}

int MtkAw87391AudioCodecDisableMic(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  if (!ops || !st) return 0;

  /* 1. Disable PMIC UL SRC, MTKAIF TX & DCCLK (mt6358_amic_disable) */
  (void)PmicUpdate(ops, st, MT6366_AFE_UL_SRC_CON0_L, 0x0001u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AFE_MTKAIF_TX_CFG, 0xFF00u, 0x3000u);
  (void)PmicWrite(ops, st, MT6366_AFE_DCCLK_CFG0, 0x2062u);

  /* 2. Disable PGA & ADC L/R */
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0xF000u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0xF000u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x0FF9u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x0FF9u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x0004u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x0004u, 0x0000u);

  /* 3. Disable MICBIAS0 & MICBIAS1 */
  (void)PmicWrite(ops, st, MT6366_AUDENC_ANA_CON9, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON10, 0x0001u, 0x0000u);

  /* 4. Reverse ADC supply (disjoint bits 0x2500 on AUDDEC_ANA_CON14) */
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON14, 0x2500u, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_AUDDEC_ANA_CON13, 0x0020u, 0x0000u);

  /* 5. Disable PMIC MISO GPIOs (mt_aif_out_event disable) */
  (void)PmicWrite(ops, st, MT6366_GPIO_MODE3_CLR, 0xFFFFu);
  (void)PmicWrite(ops, st, MT6366_GPIO_MODE3, 0x0000u);
  (void)PmicUpdate(ops, st, MT6366_GPIO_DIR0, 0xF000u, 0x0000u);

  if (!st->codec_enabled) {
    (void)PmicUpdate(ops, st, MT6366_AFE_UL_DL_CON0, 0x0001u, 0x0000u);
  }

  st->mic_codec_enabled = 0u;
  return 1;
}

int MtkAw87391AudioCodecSetMicGain(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t pga_gain_idx) {
  uint8_t g = ClampMicPgaGain(pga_gain_idx);
  if (!ops || !st) return 0;
  st->mic_pga_gain_idx = g;
  if (!st->mic_codec_enabled) return 1;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON0, 0x0700u, (uint16_t)((uint16_t)g << 8))) return 0;
  if (!PmicUpdate(ops, st, MT6366_AUDENC_ANA_CON1, 0x0700u, (uint16_t)((uint16_t)g << 8))) return 0;
  return 1;
}

int MtkAw87391AudioCodecSetGainAndMute(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                uint8_t gain_idx, uint8_t muted) {
  uint8_t target = muted ? MT6366_DL_GAIN_MUTE : ClampZcdGain(gain_idx);
  uint16_t packed = MT6366_PACK_ZCD_GAIN(target);
  if (!ops || !st) return 0;
  st->muted = muted ? 1u : 0u;
  st->zcd_gain_idx = target;
  if (!st->codec_enabled) return 1;
  if (!PmicUpdate(ops, st, MT6366_ZCD_CON1, MT6366_DL_GAIN_REG_MASK, packed)) return 0;
  if (!PmicUpdate(ops, st, MT6366_ZCD_CON2, MT6366_DL_GAIN_REG_MASK, packed)) return 0;
  if (!PmicWrite(ops, st, MT6366_ZCD_CON3, (uint16_t)target)) return 0;
  return 1;
}

/* ==================== MT6789 AFE DL1 + ADDA DL Engine ==================== */

static uint32_t GeneralRateCode(uint32_t rate) {
  switch (rate) {
    case 8000u:  return MTK_AUD_AFE_GEN_RATE_8K;
    case 16000u: return MTK_AUD_AFE_GEN_RATE_16K;
    case 32000u: return MTK_AUD_AFE_GEN_RATE_32K;
    case 44100u: return MTK_AUD_AFE_GEN_RATE_44K;
    case 48000u:
    default:     return MTK_AUD_AFE_GEN_RATE_48K;
  }
}

static uint32_t AddaDlRateCode(uint32_t rate) {
  switch (rate) {
    case 8000u:  return MTK_AUD_AFE_ADDA_RATE_8K;
    case 16000u: return MTK_AUD_AFE_ADDA_RATE_16K;
    case 32000u: return MTK_AUD_AFE_ADDA_RATE_32K;
    case 44100u: return MTK_AUD_AFE_ADDA_RATE_44K;
    case 48000u:
    default:     return MTK_AUD_AFE_ADDA_RATE_48K;
  }
}

int MtkAw87391AudioAfeInitCore(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;

  /* mt6789_afe_runtime_resume (mt6789-afe-pcm.c:2945-2951) */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUDIO_TOP_CON0,
      MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT, MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_MEMIF_CON0,
      MTK_AUD_AFE_MEMIF_CPU_HD_ALIGN | MTK_AUD_AFE_MEMIF_CPU_COMPACT, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN_24BIT, 0xFFFFFFFFu);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN_24BIT_1, 0xFFFFFFFFu);

  /* Clear stale pending IRQs & disable sinegen */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, 0xFFFFFFFFu);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_SINEGEN_CON0, 0x0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_SINEGEN_CON2,
      MTK_AUD_AFE_SINEGEN_LOOPBACK_MASK, MTK_AUD_AFE_SINEGEN_DISABLE_MODE);

  /* Enable AFE master */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DAC_CON0, MTK_AUD_AFE_DAC_CON0_AFE_ON, MTK_AUD_AFE_DAC_CON0_AFE_ON);
  return 1;
}

static void ConfigureAddaDl(const MTK_AUDIO_OPS *ops, uint32_t sample_rate) {
  uint32_t adda_rate = AddaDlRateCode(sample_rate);
  uint32_t dl_src2_con0 = (adda_rate << MTK_AUD_AFE_DL2_INPUT_MODE_SHIFT) |
                          (3u << MTK_AUD_AFE_DL2_OUTPUT_SEL_SHIFT) |
                          MTK_AUD_AFE_DL2_MUTE_CH1_OFF |
                          MTK_AUD_AFE_DL2_MUTE_CH2_OFF |
                          MTK_AUD_AFE_DL2_GAIN_ON;
  if (sample_rate == 8000u || sample_rate == 16000u) {
    dl_src2_con0 |= MTK_AUD_AFE_DL2_VOICE_MODE;
  }

  /* SUPPLY_SEQ_ADDA_AFE_ON -> AUD_PAD_TOP (preserve bit0 RG_RX_FIFO_ON if UL active) */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_DL_CON0,
      MTK_AUD_AFE_ADDA_UL_DL_AFE_ON, MTK_AUD_AFE_ADDA_UL_DL_AFE_ON);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUD_PAD_TOP, 0xFFFFFFFEu, 0x00000030u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_MTKAIF_CFG0, 0x00000000u); /* MTKAIF_PROTOCOL_1 */

  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_PREDIS_CON0, 0x0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_PREDIS_CON1, 0x0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SRC2_CON0, dl_src2_con0);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SRC2_CON1,
      (uint32_t)MTK_AUD_AFE_ADDA_DL_GAIN_NORMAL << 16);

  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SDM_DCCOMP_CON,
      MTK_AUD_AFE_SDM_ATTGAIN_MASK, MTK_AUD_AFE_SDM_ATTGAIN_NORMAL);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SDM_DITHER_CON,
      MTK_AUD_AFE_SDM_DITHER_64TAP_EN, MTK_AUD_AFE_SDM_DITHER_64TAP_EN);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SDM_AUTO_RESET_CON,
      MTK_AUD_AFE_SDM_USE_NEW_2ND_BIT, MTK_AUD_AFE_SDM_USE_NEW_2ND_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SDM_DCCOMP_CON,
      MTK_AUD_AFE_SDM_USE_3RD_BIT, 0u); /* AUDIO_SDM_2ND */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SDM_AUTO_RESET_CON, MTK_AUD_AFE_SDM_AUTO_RESET_THRESH);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SDM_AUTO_RESET_CON,
      MTK_AUD_AFE_SDM_AUTO_RESET_ON, MTK_AUD_AFE_SDM_AUTO_RESET_ON);

  /* Turn on ADDA DL SRC2 */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SRC2_CON0, MTK_AUD_AFE_DL2_SRC_ON, MTK_AUD_AFE_DL2_SRC_ON);
}

int MtkAw87391AudioAfeStartDl1Sram(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                            uint32_t sample_rate, uint32_t sram_buf_bytes,
                            uint32_t period_frames, uint8_t enable_irq) {
  uint32_t gen_rate;
  uint32_t dl1_con0;
  uint32_t pbuf;
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;
  if (sram_buf_bytes < 256u || sram_buf_bytes > MTK_AUD_DL_SRAM_MAX || (sram_buf_bytes & 63u) != 0u) {
    return 0;
  }

  /* Stop DL1 cleanly before reprogramming base/end (mtk_memif_set_addr rule) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON_CLR, MTK_AUD_AFE_AGENT_DL1_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON0, MTK_AUD_AFE_IRQ0_BIT, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, MTK_AUD_AFE_IRQ0_BIT);

  /* Program DL1 SRAM base/end (end is INCLUSIVE: base + bytes - 1) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_BASE_MSB, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_END_MSB, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_BASE, MTK_AUD_PA_SRAM);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_END, MTK_AUD_PA_SRAM + sram_buf_bytes - 1u);

  /* Configure DL1 format: S16_LE stereo, SRAM normal mode, pbuf=0 (32B) for low latency */
  gen_rate = GeneralRateCode(sample_rate);
  pbuf = (period_frames > 0u && period_frames <= 480u) ? 0u : 3u;
  dl1_con0 = (gen_rate << MTK_AUD_AFE_DL1_MODE_SHIFT) |
             (pbuf << MTK_AUD_AFE_DL1_MINLEN_SHIFT) |
             (pbuf << MTK_AUD_AFE_DL1_PBUF_SHIFT) |
             MTK_AUD_AFE_DL1_NORMAL_MODE_BIT;
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_CON0, dl1_con0);

  /* Connect DL1 CH1/CH2 -> ADDA DL O3/O4 crossbar */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN3, MTK_AUD_AFE_I_DL1_CH1_BIT, MTK_AUD_AFE_I_DL1_CH1_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN4, MTK_AUD_AFE_I_DL1_CH2_BIT, MTK_AUD_AFE_I_DL1_CH2_BIT);

  /* Bring up ADDA DL + MTKAIF */
  ConfigureAddaDl(ops, sample_rate);

  /* Enable DL1 DMA agent via bit-banding SET register */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON_SET, MTK_AUD_AFE_AGENT_DL1_BIT);

  /* Configure & enable IRQ0 if requested */
  if (enable_irq && period_frames > 0u) {
    uint32_t cnt = period_frames & MTK_AUD_AFE_IRQ_CNT_MASK;
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CNT0, MTK_AUD_AFE_IRQ_CNT_MASK, cnt);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON1, 0xFu, gen_rate);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_EN, MTK_AUD_AFE_IRQ0_BIT, MTK_AUD_AFE_IRQ0_BIT);
    W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, MTK_AUD_AFE_IRQ0_BIT);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON0, MTK_AUD_AFE_IRQ0_BIT, MTK_AUD_AFE_IRQ0_BIT);
  }

  st->sample_rate = sample_rate;
  st->sram_buf_bytes = sram_buf_bytes;
  st->period_frames = period_frames;
  st->afe_running = 1u;
  return 1;
}

int MtkAw87391AudioAfeStopDl1(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;

  /* Stop DL1 agent & IRQ0 (mtk_afe_fe_trigger STOP) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON_CLR, MTK_AUD_AFE_AGENT_DL1_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON0, MTK_AUD_AFE_IRQ0_BIT, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, MTK_AUD_AFE_IRQ0_BIT);

  /* Turn off ADDA DL SRC2, wait >= 125us (1/8kHz) before ADDA_AFE_ON off (keep on if UL active) */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_DL_SRC2_CON0, MTK_AUD_AFE_DL2_SRC_ON, 0u);
  DelayUs(ops, 150u);
  if (!st->afe_ul_running) {
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_DL_CON0, MTK_AUD_AFE_ADDA_UL_DL_AFE_ON, 0u);
  }

  /* Disconnect DL1 crossbar */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN3, MTK_AUD_AFE_I_DL1_CH1_BIT, 0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN4, MTK_AUD_AFE_I_DL1_CH2_BIT, 0u);

  st->afe_running = 0u;
  return 1;
}

static uint32_t AddaUlVoiceMode(uint32_t rate) {
  switch (rate) {
    case 8000u:  return 0u;
    case 16000u: return 1u;
    case 32000u: return 2u;
    case 48000u:
    default:     return 3u;
  }
}

static void ConfigureAddaUl(const MTK_AUDIO_OPS *ops, uint32_t sample_rate) {
  uint32_t voice_mode = AddaUlVoiceMode(sample_rate);
  uint32_t ul_src_con0 = (voice_mode << MTK_AUD_AFE_UL_VOICE_MODE_SHIFT) | MTK_AUD_AFE_UL_IIR_ON;

  /* Ensure ADDA master enabled + UL FIFO un-reset (bit 28 = 0, mtk_dai_adda_widgets[8]) */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_DL_CON0,
      MTK_AUD_AFE_ADDA_UL_DL_AFE_ON | MTK_AUD_AFE_ADDA_UL_DL_FIFO_CLR,
      MTK_AUD_AFE_ADDA_UL_DL_AFE_ON);
  /* AUD_PAD_TOP = 0x31: MTKAIF Protocol 1 (0x30) + bit 0 RG_RX_FIFO_ON (mtk_dai_adda_widgets[5]) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUD_PAD_TOP, 0x00000031u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_MTKAIF_CFG0, 0x00000000u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_MTKAIF_RX_CFG0, 0x00000000u); /* Protocol 1 AMIC */

  /* 48 kHz IIR DC-removal high-pass filter (mtk_dai_adda_hw_params exact) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_IIR_COEF_02_01, 0x00000000u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_IIR_COEF_04_03, 0x00003FB8u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_IIR_COEF_06_05, 0x3FB80000u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_IIR_COEF_08_07, 0x3FB80000u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_IIR_COEF_10_09, 0x0000C048u);

  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_SRC_CON1, 0x00000001u, 0x00000000u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_SRC_CON0, ul_src_con0);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_SRC_CON0, MTK_AUD_AFE_UL_SRC_ON, MTK_AUD_AFE_UL_SRC_ON);
}

int MtkAw87391AudioAfeStartVul12Sram(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                              uint32_t sample_rate, uint32_t sram_buf_bytes,
                              uint32_t period_frames, uint8_t enable_irq) {
  uint32_t gen_rate;
  uint32_t vul12_con0;
  uint32_t base_pa = MTK_AUD_PA_SRAM + MTK_AUD_UL_SRAM_OFFSET;
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;
  if (sram_buf_bytes < 256u || sram_buf_bytes > MTK_AUD_UL_SRAM_MAX || (sram_buf_bytes & 63u) != 0u) {
    return 0;
  }

  /* Stop VUL12 & IRQ1 cleanly before reprogramming base/end */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON_CLR, MTK_AUD_AFE_AGENT_VUL12_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON0, MTK_AUD_AFE_IRQ1_BIT, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, MTK_AUD_AFE_IRQ1_BIT);

  /* Program VUL12 SRAM base/end in dedicated 0x8000..0xBFFF partition (end is INCLUSIVE) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_BASE_MSB, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_END_MSB, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_BASE, base_pa);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_END, base_pa + sram_buf_bytes - 1u);

  /* Configure VUL12 format: S16_LE stereo (mono=0, hd=0), SRAM normal mode (bit 5 = 1) */
  gen_rate = GeneralRateCode(sample_rate);
  vul12_con0 = (gen_rate << MTK_AUD_AFE_VUL12_MODE_SHIFT) | MTK_AUD_AFE_VUL12_NORMAL_MODE_BIT;
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_CON0, vul12_con0);

  /* Connect ADDA_UL CH1/CH2 -> UL1 (VUL12) CH1/CH2 crossbar (0x0470 bit 3, 0x0474 bit 4) */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN_UL1_CH1,
      MTK_AUD_AFE_I_ADDA_UL_CH1_BIT, MTK_AUD_AFE_I_ADDA_UL_CH1_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN_UL1_CH2,
      MTK_AUD_AFE_I_ADDA_UL_CH2_BIT, MTK_AUD_AFE_I_ADDA_UL_CH2_BIT);

  /* Bring up ADDA UL + IIR + MTKAIF Protocol 1 RX */
  ConfigureAddaUl(ops, sample_rate);

  /* Enable VUL12 DMA agent (bit 31 via AGENT_ON_SET) */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON_SET, MTK_AUD_AFE_AGENT_VUL12_BIT);

  /* Configure & enable IRQ1 (cnt=0x03AC, con1 shift=4, bit 1) */
  if (enable_irq && period_frames > 0u) {
    uint32_t cnt = period_frames & MTK_AUD_AFE_IRQ_CNT_MASK;
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CNT1, MTK_AUD_AFE_IRQ_CNT_MASK, cnt);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON1,
        0xFu << MTK_AUD_AFE_IRQ1_MODE_SHIFT, gen_rate << MTK_AUD_AFE_IRQ1_MODE_SHIFT);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_EN, MTK_AUD_AFE_IRQ1_BIT, MTK_AUD_AFE_IRQ1_BIT);
    W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, MTK_AUD_AFE_IRQ1_BIT);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON0, MTK_AUD_AFE_IRQ1_BIT, MTK_AUD_AFE_IRQ1_BIT);
  }

  st->ul_sample_rate = sample_rate;
  st->ul_sram_buf_bytes = sram_buf_bytes;
  st->ul_period_frames = period_frames;
  st->afe_ul_running = 1u;
  return 1;
}

int MtkAw87391AudioAfeStopVul12(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;

  /* Stop VUL12 agent & IRQ1 */
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON_CLR, MTK_AUD_AFE_AGENT_VUL12_BIT);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CON0, MTK_AUD_AFE_IRQ1_BIT, 0u);
  W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, MTK_AUD_AFE_IRQ1_BIT);

  /* Turn off ADDA UL SRC, disable RX FIFO (AUD_PAD_TOP bit 0) & reset UL FIFO */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_SRC_CON0, MTK_AUD_AFE_UL_SRC_ON, 0u);
  DelayUs(ops, 150u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_AUD_PAD_TOP, 0x00000001u, 0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_DL_CON0,
      MTK_AUD_AFE_ADDA_UL_DL_FIFO_CLR, MTK_AUD_AFE_ADDA_UL_DL_FIFO_CLR);
  if (!st->afe_running) {
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_DL_CON0, MTK_AUD_AFE_ADDA_UL_DL_AFE_ON, 0u);
  }

  /* Disconnect UL1 crossbar */
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN_UL1_CH1, MTK_AUD_AFE_I_ADDA_UL_CH1_BIT, 0u);
  U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_CONN_UL1_CH2, MTK_AUD_AFE_I_ADDA_UL_CH2_BIT, 0u);

  st->afe_ul_running = 0u;
  return 1;
}

int MtkAw87391AudioAfeSineGenSet(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t enable) {
  if (!ops || !st || !ops->mmio_read32 || !ops->mmio_write32) return 0;
  if (enable) {
    ConfigureAddaDl(ops, 48000u);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_SINEGEN_CON2,
        MTK_AUD_AFE_SINEGEN_LOOPBACK_MASK, MTK_AUD_AFE_SINEGEN_O3O4_ADDA_DL);
    /* DAC_EN=1, 48kHz (10) on CH1/CH2, amp_div=6 (-12dB), freq_div=1 (~750Hz) */
    W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_SINEGEN_CON0, 0x04AC2AC1u);
  } else {
    W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_SINEGEN_CON0, 0x0u);
    U32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_SINEGEN_CON2,
        MTK_AUD_AFE_SINEGEN_LOOPBACK_MASK, MTK_AUD_AFE_SINEGEN_DISABLE_MODE);
  }
  return 1;
}

/* ==================== Aligned 32-bit SRAM Feeder & Position/IRQ ==================== */

void MtkAw87391AudioSramZero(const MTK_AUDIO_OPS *ops, uint32_t byte_offset, uint32_t byte_len) {
  uint32_t off;
  if (!ops || !ops->mmio_write32) return;
  off = byte_offset & ~3u;
  byte_len &= ~3u;
  while (byte_len > 0u && off + 4u <= MTK_AUD_SRAM_SIZE) {
    W32(ops, MTK_AUD_REG_SRAM, off, 0u);
    off += 4u;
    byte_len -= 4u;
  }
}

void MtkAw87391AudioSramWriteRingScaled16(const MTK_AUDIO_OPS *ops,
                                   uint32_t sram_buf_bytes,
                                   uint32_t sram_write_offset,
                                   const int16_t *src_pcm,
                                   uint32_t byte_count,
                                   uint16_t gain_q15,
                                   uint8_t muted) {
  uint32_t frames;
  uint32_t i;
  uint32_t pos;
  if (!ops || !ops->mmio_write32 || sram_buf_bytes == 0u || sram_buf_bytes > MTK_AUD_SRAM_SIZE) {
    return;
  }
  sram_buf_bytes &= ~3u;
  if (sram_buf_bytes == 0u) return;
  pos = (sram_write_offset % sram_buf_bytes) & ~3u;
  frames = byte_count / 4u;

  for (i = 0u; i < frames; ++i) {
    uint32_t word = 0u;
    if (!muted && src_pcm != NULL && gain_q15 != 0u) {
      int32_t l = (int32_t)src_pcm[i * 2u];
      int32_t r = (int32_t)src_pcm[i * 2u + 1u];
      if (gain_q15 < 32768u) {
        l = (l * (int32_t)gain_q15) >> 15;
        r = (r * (int32_t)gain_q15) >> 15;
      }
      word = ((uint32_t)(uint16_t)(int16_t)l) | (((uint32_t)(uint16_t)(int16_t)r) << 16);
    }
    W32(ops, MTK_AUD_REG_SRAM, pos, word);
    pos += 4u;
    if (pos >= sram_buf_bytes) pos = 0u;
  }
}

void MtkAw87391AudioSramReadRingScaled16(const MTK_AUDIO_OPS *ops,
                                   uint32_t sram_base_offset,
                                   uint32_t sram_buf_bytes,
                                   uint32_t sram_read_offset,
                                   int16_t *dst_pcm,
                                   uint32_t byte_count,
                                   uint32_t gain_q15,
                                   uint8_t muted) {
  uint32_t frames;
  uint32_t i;
  uint32_t pos;
  if (!ops || !ops->mmio_read32 || !dst_pcm || sram_buf_bytes == 0u ||
      sram_base_offset + sram_buf_bytes > MTK_AUD_SRAM_SIZE) {
    return;
  }
  sram_buf_bytes &= ~3u;
  if (sram_buf_bytes == 0u) return;
  pos = (sram_read_offset % sram_buf_bytes) & ~3u;
  frames = byte_count / 4u;

  for (i = 0u; i < frames; ++i) {
    uint32_t word = R32(ops, MTK_AUD_REG_SRAM, sram_base_offset + pos);
    if (muted || gain_q15 == 0u) {
      dst_pcm[i * 2u] = 0;
      dst_pcm[i * 2u + 1u] = 0;
    } else {
      int32_t l = (int32_t)(int16_t)(word & 0xFFFFu);
      int32_t r = (int32_t)(int16_t)((word >> 16) & 0xFFFFu);
      if (gain_q15 != 32768u) {
        l = (l * (int32_t)gain_q15) >> 15;
        r = (r * (int32_t)gain_q15) >> 15;
        if (l > 32767) l = 32767;
        if (l < -32768) l = -32768;
        if (r > 32767) r = 32767;
        if (r < -32768) r = -32768;
      }
      dst_pcm[i * 2u] = (int16_t)l;
      dst_pcm[i * 2u + 1u] = (int16_t)r;
    }
    pos += 4u;
    if (pos >= sram_buf_bytes) pos = 0u;
  }
}

uint32_t MtkAw87391AudioAfeGetDl1PositionBytes(const MTK_AUDIO_OPS *ops, const MTK_AUDIO_STATE *st) {
  uint32_t cur;
  if (!ops || !st || !ops->mmio_read32 || st->sram_buf_bytes == 0u) return 0u;
  cur = R32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_CUR);
  if (cur < MTK_AUD_PA_SRAM) return 0u;
  cur -= MTK_AUD_PA_SRAM;
  if (cur >= st->sram_buf_bytes) cur %= st->sram_buf_bytes;
  return cur & ~3u;
}

uint32_t MtkAw87391AudioAfeGetVul12PositionBytes(const MTK_AUDIO_OPS *ops, const MTK_AUDIO_STATE *st) {
  uint32_t cur;
  uint32_t base_pa = MTK_AUD_PA_SRAM + MTK_AUD_UL_SRAM_OFFSET;
  if (!ops || !st || !ops->mmio_read32 || st->ul_sram_buf_bytes == 0u) return 0u;
  cur = R32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_CUR);
  if (cur < base_pa) return 0u;
  cur -= base_pa;
  if (cur >= st->ul_sram_buf_bytes) cur %= st->ul_sram_buf_bytes;
  return cur & ~3u;
}

uint32_t MtkAw87391AudioAfeAckIrq0(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st) {
  uint32_t en, status, mcu_status;
  if (!ops || !ops->mmio_read32 || !ops->mmio_write32) return 0u;
  en = R32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_EN);
  status = R32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_STATUS);
  mcu_status = status & en;
  if (mcu_status != 0u) {
    W32(ops, MTK_AUD_REG_AFE, MTK_AUD_AFE_IRQ_MCU_CLR, mcu_status);
    if (st) {
      if (mcu_status & MTK_AUD_AFE_IRQ0_BIT) st->irq_count++;
      if (mcu_status & MTK_AUD_AFE_IRQ1_BIT) st->ul_irq_count++;
    }
  }
  return mcu_status;
}

/* ==================== Integer-only Sine & dB-to-Q15 Helpers ==================== */

static int16_t SampleQuarterSine(uint8_t phase8) {
  uint8_t q = (uint8_t)(phase8 >> 6);
  uint8_t idx = (uint8_t)(phase8 & 63u);
  int32_t mag;
  if (q == 0u) {
    mag = (int32_t)kQuarterSine[idx];
  } else if (q == 1u) {
    mag = (int32_t)kQuarterSine[64u - idx];
  } else if (q == 2u) {
    mag = -(int32_t)kQuarterSine[idx];
  } else {
    mag = -(int32_t)kQuarterSine[64u - idx];
  }
  if (mag > 32767) mag = 32767;
  if (mag < -32767) mag = -32767;
  return (int16_t)mag;
}

void MtkAw87391AudioGenerateSineS16Stereo(int16_t *dst, uint32_t frame_count,
                                   uint32_t sample_rate, uint32_t freq_hz,
                                   uint16_t amplitude, uint32_t *phase_acc) {
  uint32_t i;
  uint32_t step;
  uint32_t ph = phase_acc ? *phase_acc : 0u;
  if (!dst || sample_rate == 0u) return;
  /* 32-bit phase accumulator: top 8 bits select 0..255 cycle position */
  step = (uint32_t)((((uint64_t)freq_hz) << 32) / (uint64_t)sample_rate);
  for (i = 0u; i < frame_count; ++i) {
    int32_t s = SampleQuarterSine((uint8_t)(ph >> 24));
    int16_t out = (int16_t)((s * (int32_t)amplitude) >> 15);
    dst[i * 2u] = out;
    dst[i * 2u + 1u] = out;
    ph += step;
  }
  if (phase_acc) *phase_acc = ph;
}

uint16_t MtkAw87391AudioDbFixedToQ15(int32_t db_1_65536) {
  uint32_t neg_db_fixed;
  uint32_t whole_db;
  uint32_t frac;
  uint32_t lo, hi;
  if (db_1_65536 >= 0) return 32768u;
  if (db_1_65536 <= -(64 * 65536)) return 0u;
  neg_db_fixed = (uint32_t)(-db_1_65536);
  whole_db = neg_db_fixed >> 16;
  frac = neg_db_fixed & 0xFFFFu;
  if (whole_db >= 64u) return 0u;
  hi = kNegDbToQ15[whole_db];
  lo = kNegDbToQ15[whole_db + 1u];
  return (uint16_t)(hi - (((hi - lo) * frac) >> 16));
}
