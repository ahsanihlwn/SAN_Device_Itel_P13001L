/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * Freestanding MT6789 (MT6789 + MT6366 + dual AW87559) Audio Core API.
 * Compiles cleanly in host GCC (-Werror -fsanitize=undefined), UEFI CLANG38,
 * and Windows ARM64 WDK kernel mode (PortCls WaveRT).
 */
#ifndef MTK_AUDIO_CORE_H_
#define MTK_AUDIO_CORE_H_

#include <stdint.h>
#include <stddef.h>
#include "MtkAudioRegs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MTK_AUD_REG_TOPCKGEN = 0,
  MTK_AUD_REG_INFRACFG = 1,
  MTK_AUD_REG_GPIO     = 2,
  MTK_AUD_REG_SCPSYS   = 3,
  MTK_AUD_REG_APMIXED  = 4,
  MTK_AUD_REG_IMPC     = 5,
  MTK_AUD_REG_AFE      = 6,
  MTK_AUD_REG_SRAM     = 7,
  MTK_AUD_REG_I2C6     = 8,
  MTK_AUD_REG_COUNT
} MTK_AUDIO_REGION;

typedef struct {
  void *ctx;
  uint32_t (*mmio_read32)(void *ctx, MTK_AUDIO_REGION region, uint32_t offset);
  void     (*mmio_write32)(void *ctx, MTK_AUDIO_REGION region, uint32_t offset, uint32_t value);
  uint16_t (*mmio_read16)(void *ctx, MTK_AUDIO_REGION region, uint32_t offset);
  void     (*mmio_write16)(void *ctx, MTK_AUDIO_REGION region, uint32_t offset, uint16_t value);
  uint8_t  (*mmio_read8)(void *ctx, MTK_AUDIO_REGION region, uint32_t offset);
  void     (*mmio_write8)(void *ctx, MTK_AUDIO_REGION region, uint32_t offset, uint8_t value);

  /* MT6366 PMIC codec access (direct PWRAP in UEFI, allowlisted IOCTL to Mtk6366Battery in Windows) */
  int (*pmic_read16)(void *ctx, uint16_t reg, uint16_t *out);
  int (*pmic_write16)(void *ctx, uint16_t reg, uint16_t value);

  /* Optional override for I2C6 byte access; if NULL, AudioCore drives I2C6 MMIO directly. */
  int (*i2c6_read8)(void *ctx, uint8_t addr7, uint8_t reg, uint8_t *out);
  int (*i2c6_write8)(void *ctx, uint8_t addr7, uint8_t reg, uint8_t value);

  void (*delay_us)(void *ctx, uint32_t us);
} MTK_AUDIO_OPS;

typedef struct {
  uint8_t reg;
  uint8_t val;
} AW87559_REG_PAIR;

typedef struct {
  uint8_t  amp_left_present;
  uint8_t  amp_right_present;
  uint8_t  amp_left_id;
  uint8_t  amp_right_id;
  uint8_t  has_scpsys_infra_gpio; /* 1 in UEFI pre-init; 0 in Windows (disjoint from SANI0006) */
  uint8_t  codec_enabled;
  uint8_t  mic_codec_enabled;
  uint8_t  amps_enabled;
  uint8_t  afe_running;
  uint8_t  afe_ul_running;
  uint8_t  muted;
  uint8_t  mic_muted;
  uint8_t  zcd_gain_idx;          /* MT6366 DL PGA index: 0..18 or 0x1F mute */
  uint8_t  mic_pga_gain_idx;      /* MT6366 UL PGA index: 0..4 (0..+24 dB in 6 dB steps) */
  uint32_t sample_rate;           /* 48000 default */
  uint32_t sram_buf_bytes;        /* multiple of 64, <= MTK_AUD_DL_SRAM_MAX */
  uint32_t period_frames;         /* frames per AFE IRQ0 */
  uint32_t ul_sample_rate;        /* 48000 default */
  uint32_t ul_sram_buf_bytes;     /* multiple of 64, <= MTK_AUD_UL_SRAM_MAX */
  uint32_t ul_period_frames;      /* frames per AFE IRQ1 */
  uint32_t irq_count;
  uint32_t ul_irq_count;
  uint32_t i2c6_err_count;
  uint32_t pmic_err_count;
} MTK_AUDIO_STATE;

/* Stock MT6789 AW87559 "Music" profile (40 pairs from vendor/firmware/aw87xxx_acf.bin) */
extern const AW87559_REG_PAIR gAw87391MusicProfile[AW87559_MUSIC_PAIR_COUNT];

/* Strict MT6366 PMIC audio register allowlist (shared by Mtk6366Battery IOCTL gate & AudioCore) */
int MtkAw87391AudioIsAllowedPmicReg(uint16_t reg);

/* MT6789 APLL PCW/postdiv calculator (exact match to drivers/clk/mediatek/clk-pll.c) */
void MtkAw87391AudioCalcPllParams(uint32_t target_hz, uint32_t *pcw_out, uint32_t *postdiv_out);
uint32_t MtkAw87391AudioRecalcPllHz(uint32_t pcw, uint32_t postdiv);

/* Initialization & state helpers */
void MtkAw87391AudioStateInit(MTK_AUDIO_STATE *st, uint8_t has_scpsys_infra_gpio);

/* UEFI pre-init (SCPSYS Audio PD + INFRACFG_AO clocks + GPIO pinmux & switches) */
int MtkAw87391AudioBootPreInit(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);

/* Clock & APLL2 (196.608 MHz) / TOPCKGEN / IMP_IIC_WRAP_C / AFE gate bring-up
 * Safe to run both in UEFI and in Windows (touches only SANI0008-owned windows
 * plus INFRACFG if st->has_scpsys_infra_gpio == 1). */
int MtkAw87391AudioClocksInit(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint32_t sample_rate);

/* Gate AFE functional clocks + TOPCKGEN APLL muxes + unprepare APLL1/APLL2 during
 * idle D3 / Modern Standby (exact clk-pll.c mtk_pll_unprepare). Strictly preserves
 * TOPCKGEN I2C root clock, IMP_IIC_WRAP_C I2C6 leaf clock (AW35615 Type-C proxy),
 * and 26 MHz AFE AHB bus muxes so D3 never breaks USB hot-plug or hangs MMIO. */
int MtkAw87391AudioClocksDisable(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);

/* MT6983-compatible I2C6 PIO helper targeting AW87559 (0x58 / 0x59) */
int MtkAw87391AudioI2c6ReadReg(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                        uint8_t addr7, uint8_t reg, uint8_t *out);
int MtkAw87391AudioI2c6WriteReg(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                         uint8_t addr7, uint8_t reg, uint8_t val);

/* Strictly allowlisted I2C6 PIO helper targeting AW35615 Type-C CC controller (7-bit 0x22 only) */
int MtkAw87391AudioI2c6Aw35615Read(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                   uint8_t reg, uint8_t *out, uint8_t len);
int MtkAw87391AudioI2c6Aw35615Write(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                    uint8_t reg, const uint8_t *data, uint8_t len);

/* Dual AW87559 smart speaker amplifier control (0x58 & 0x59) */
int MtkAw87391AudioAmpsProbe(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);
int MtkAw87391AudioAmpsEnableMusic(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);
int MtkAw87391AudioAmpsDisable(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);

/* MT6366 PMIC codec digital + dual-speaker analog control (mtk_hp_dual_spk_enable) */
int MtkAw87391AudioCodecEnableDualSpk(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t gain_idx);
int MtkAw87391AudioCodecDisableDualSpk(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);
int MtkAw87391AudioCodecSetGainAndMute(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                                uint8_t gain_idx, uint8_t muted);

/* MT6366 PMIC dual analog MEMS microphone control (AIN2 Main + AIN0 Sub, Protocol 1) */
int MtkAw87391AudioCodecEnableMic(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t pga_gain_idx);
int MtkAw87391AudioCodecDisableMic(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);
int MtkAw87391AudioCodecSetMicGain(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t pga_gain_idx);

/* MT6789 AFE DL1 (0..32 KiB SRAM) + VUL12 (32..48 KiB SRAM) + ADDA DL/UL engine */
int MtkAw87391AudioAfeInitCore(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);
int MtkAw87391AudioAfeStartDl1Sram(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                            uint32_t sample_rate, uint32_t sram_buf_bytes,
                            uint32_t period_frames, uint8_t enable_irq);
int MtkAw87391AudioAfeStopDl1(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);
int MtkAw87391AudioAfeStartVul12Sram(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st,
                              uint32_t sample_rate, uint32_t sram_buf_bytes,
                              uint32_t period_frames, uint8_t enable_irq);
int MtkAw87391AudioAfeStopVul12(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);

/* Hardware sine-wave generator test (proves AFE -> MTKAIF -> MT6366 -> AW87559) */
int MtkAw87391AudioAfeSineGenSet(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st, uint8_t enable);

/* 32-bit aligned Audio SRAM ring buffer writer (immune to ARM64 unaligned Device-memory faults) */
void MtkAw87391AudioSramZero(const MTK_AUDIO_OPS *ops, uint32_t byte_offset, uint32_t byte_len);
void MtkAw87391AudioSramWriteRingScaled16(const MTK_AUDIO_OPS *ops,
                                   uint32_t sram_buf_bytes,
                                   uint32_t sram_write_offset,
                                   const int16_t *src_pcm,
                                   uint32_t byte_count,
                                   uint16_t gain_q15,
                                   uint8_t muted);

/* 32-bit aligned Audio SRAM ring buffer reader for VUL12 capture (at MTK_AUD_UL_SRAM_OFFSET) */
void MtkAw87391AudioSramReadRingScaled16(const MTK_AUDIO_OPS *ops,
                                   uint32_t sram_base_offset,
                                   uint32_t sram_buf_bytes,
                                   uint32_t sram_read_offset,
                                   int16_t *dst_pcm,
                                   uint32_t byte_count,
                                   uint32_t gain_q15,
                                   uint8_t muted);

/* Live hardware read/write pointers & IRQ0/IRQ1 ack */
uint32_t MtkAw87391AudioAfeGetDl1PositionBytes(const MTK_AUDIO_OPS *ops, const MTK_AUDIO_STATE *st);
uint32_t MtkAw87391AudioAfeGetVul12PositionBytes(const MTK_AUDIO_OPS *ops, const MTK_AUDIO_STATE *st);
uint32_t MtkAw87391AudioAfeAckIrq0(const MTK_AUDIO_OPS *ops, MTK_AUDIO_STATE *st);

/* Deterministic 48 kHz 16-bit stereo sine wave helper (no floating-point needed!) */
void MtkAw87391AudioGenerateSineS16Stereo(int16_t *dst, uint32_t frame_count,
                                   uint32_t sample_rate, uint32_t freq_hz,
                                   uint16_t amplitude, uint32_t *phase_acc);

/* Convert attenuation in 1/65536 dB (Windows KS fixed-point dB, <= 0) to Q15 linear multiplier */
uint16_t MtkAw87391AudioDbFixedToQ15(int32_t db_1_65536);

#ifdef __cplusplus
}
#endif

#endif /* MTK_AUDIO_CORE_H_ */
