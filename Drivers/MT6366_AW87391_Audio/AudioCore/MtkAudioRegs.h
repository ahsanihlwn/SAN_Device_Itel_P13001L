/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * MT6789 (MediaTek MT6789 Platform / MT6789 + MT6366 + dual AW87559 quad speakers)
 * hardware audio register contract.
 *
 * Every address, bitfield, clock mux, power domain, GPIO pinmux, MT6366 codec
 * register, and AW87559 smart-PA sequence below is derived directly from:
 *   - Stock MT6789 DTB (MT6789/vendor_boot/dtb/0.dts) & DTBO (MT6789/dtbo.img)
 *   - Stock MT6789 modules (mt6789-mt6366.ko, snd-soc-mt6366.ko, aw87xxx_sound.ko)
 *   - Stock MT6789 firmware (vendor/firmware/aw87xxx_acf.bin)
 *   - Supplied MT6789 Linux kernel sources (sound/soc/mediatek/mt6789/,
 *     sound/soc/codecs/mt6358.c, drivers/clk/mediatek/clk-mt6789.c,
 *     drivers/soc/mediatek/mtk-scpsys.c, drivers/pinctrl/mediatek/pinctrl-mt6789.c)
 *
 * Zero invented addresses, IRQs, or bitfields.
 */
#ifndef MTK_AUDIO_REGS_H_
#define MTK_AUDIO_REGS_H_

#include <stdint.h>

/* ==================== Physical Base Addresses ==================== */
#define MTK_AUD_PA_TOPCKGEN         0x10000000u
#define MTK_AUD_PA_INFRACFG_AO      0x10001000u
#define MTK_AUD_PA_GPIO             0x10005000u
#define MTK_AUD_PA_SCPSYS           0x10006000u
#define MTK_AUD_PA_APMIXEDSYS       0x1000C000u
#define MTK_AUD_PA_PWRAP            0x10026000u
#define MTK_AUD_PA_I2C6             0x1101A000u
#define MTK_AUD_PA_IMP_IIC_WRAP_C   0x1101B000u
#define MTK_AUD_PA_AFE              0x11210000u
#define MTK_AUD_PA_SRAM             0x11212000u

#define MTK_AUD_PAGE_SIZE           0x00001000u
#define MTK_AUD_AFE_SIZE            0x00002000u
#define MTK_AUD_SRAM_SIZE           0x0000D000u  /* 52 KiB on-chip audio SRAM */

/* GICv3 Interrupt ID for MT6789 AFE_IRQ_MCU: SPI 0xEA (234) + 32 = 266 */
#define MTK_AUD_IRQ_AFE_SPI         0x00EAu
#define MTK_AUD_IRQ_AFE_INTID       (MTK_AUD_IRQ_AFE_SPI + 32u)

/* ==================== SCPSYS / SPM Audio Power Domain (0x10006000) ==================== */
#define MTK_AUD_SCPSYS_PWR_STATUS       0x016Cu
#define MTK_AUD_SCPSYS_PWR_STATUS_2ND   0x0170u
#define MTK_AUD_SCPSYS_AUDIO_PWR_CON    0x0358u  /* MT6789_POWER_DOMAIN_AUDIO = 11 */
#define MTK_AUD_SCPSYS_AUDIO_STA_BIT    (1u << 22)
#define MTK_AUD_SCPSYS_PWR_RST_B        (1u << 0)
#define MTK_AUD_SCPSYS_PWR_ISO          (1u << 1)
#define MTK_AUD_SCPSYS_PWR_ON           (1u << 2)
#define MTK_AUD_SCPSYS_PWR_ON_2ND       (1u << 3)
#define MTK_AUD_SCPSYS_PWR_CLK_DIS      (1u << 4)
#define MTK_AUD_SCPSYS_SRAM_PDN         (1u << 8)
#define MTK_AUD_SCPSYS_SRAM_PDN_ACK     (1u << 12)

/* ==================== INFRACFG_AO (0x10001000) ==================== */
#define MTK_AUD_INFRA_PERI_BUS_DCM_CTRL 0x0074u
#define MTK_AUD_INFRA_PERI_AUDIO_DCM    (1u << 29)
#define MTK_AUD_INFRA_CG0_SET           0x0080u
#define MTK_AUD_INFRA_CG0_CLR           0x0084u
#define MTK_AUD_INFRA_CG0_STA           0x0090u
#define MTK_AUD_INFRA_CG0_I2C_PSEUDO    (1u << 11)
#define MTK_AUD_INFRA_CG1_SET           0x0088u
#define MTK_AUD_INFRA_CG1_CLR           0x008Cu
#define MTK_AUD_INFRA_CG1_STA           0x0094u
#define MTK_AUD_INFRA_CG1_AUDIO         (1u << 25)
#define MTK_AUD_INFRA_CG2_SET           0x00A4u
#define MTK_AUD_INFRA_CG2_CLR           0x00A8u
#define MTK_AUD_INFRA_CG2_STA           0x00ACu
#define MTK_AUD_INFRA_CG2_AUDIO26M      (1u << 4)
/* Bus protection for MT6789_POWER_DOMAIN_AUDIO (MT6789_TOP_AXI_PROT_EN_2_AUDIO = BIT(4)) */
#define MTK_AUD_INFRA_PROT2_EN          0x0710u
#define MTK_AUD_INFRA_PROT2_SET         0x0714u
#define MTK_AUD_INFRA_PROT2_CLR         0x0718u
#define MTK_AUD_INFRA_PROT2_STA         0x0724u
#define MTK_AUD_INFRA_PROT2_AUDIO_BIT   (1u << 4)

/* ==================== IMP_IIC_WRAP_C (0x1101B000) ==================== */
#define MTK_AUD_IMPC_AP_CLOCK_STA       0x0E00u
#define MTK_AUD_IMPC_AP_CLOCK_CLR       0x0E04u
#define MTK_AUD_IMPC_AP_CLOCK_SET       0x0E08u
#define MTK_AUD_IMPC_I2C6_BIT           (1u << 2)

/* ==================== APMIXEDSYS (0x1000C000) ==================== */
#define MTK_AUD_APMIXED_AP_PLL_CON3     0x000Cu
#define MTK_AUD_APMIXED_APLL1_TUNER_EN  (1u << 0)
#define MTK_AUD_APMIXED_APLL2_TUNER_EN  (1u << 5)
#define MTK_AUD_APMIXED_APLL1_TUNER_CON0 0x0040u
#define MTK_AUD_APMIXED_APLL2_TUNER_CON0 0x0044u

#define MTK_AUD_APMIXED_APLL1_CON0      0x0318u
#define MTK_AUD_APMIXED_APLL1_CON1      0x031Cu
#define MTK_AUD_APMIXED_APLL1_CON2      0x0320u
#define MTK_AUD_APMIXED_APLL1_CON4      0x0328u

#define MTK_AUD_APMIXED_APLL2_CON0      0x032Cu
#define MTK_AUD_APMIXED_APLL2_CON1      0x0330u
#define MTK_AUD_APMIXED_APLL2_CON2      0x0334u
#define MTK_AUD_APMIXED_APLL2_CON4      0x033Cu

#define MTK_AUD_PLL_CON0_EN             (1u << 0)
#define MTK_AUD_PLL_CON1_PD_SHIFT       24u
#define MTK_AUD_PLL_CON1_PD_MASK        (0x7u << 24)
#define MTK_AUD_PLL_CON1_PCW_CHG        (1u << 31)
#define MTK_AUD_PLL_CON4_PWR_ON         (1u << 0)
#define MTK_AUD_PLL_CON4_ISO_EN         (1u << 1)

/* MT6789 PLL constants from clk-mt6789.c */
#define MTK_AUD_CLK26M_HZ               26000000u
#define MTK_AUD_PLL_FMIN_HZ             1500000000ULL
#define MTK_AUD_PLL_FMAX_HZ             3800000000ULL
#define MTK_AUD_PLL_INTEGER_BITS        8u
#define MTK_AUD_PLL_PCW_BITS            32u
#define MTK_AUD_APLL1_TARGET_HZ         180633600u  /* 44.1 kHz family */
#define MTK_AUD_APLL2_TARGET_HZ         196608000u  /* 48 kHz family */

/* ==================== TOPCKGEN (0x10000000) ==================== */
#define MTK_AUD_TOP_CLK_CFG_UPDATE1     0x0008u

#define MTK_AUD_TOP_CLK_CFG_7           0x0080u
#define MTK_AUD_TOP_CLK_CFG_7_SET       0x0084u
#define MTK_AUD_TOP_CLK_CFG_7_CLR       0x0088u
/* audio_sel: lsb=24, width=2, pdn=31, upd1_bit=0, parent 0=clk26m */
#define MTK_AUD_TOP_AUDIO_SHIFT         24u
#define MTK_AUD_TOP_AUDIO_MASK          (0x3u << 24)
#define MTK_AUD_TOP_AUDIO_PDN           (1u << 31)
#define MTK_AUD_TOP_AUDIO_UPD1          (1u << 0)

#define MTK_AUD_TOP_CLK_CFG_8           0x0090u
#define MTK_AUD_TOP_CLK_CFG_8_SET       0x0094u
#define MTK_AUD_TOP_CLK_CFG_8_CLR       0x0098u
/* aud_intbus_sel: lsb=0, width=2, pdn=7, upd1_bit=1, parent 0=clk26m, 1=mainpll_d4_d4 */
#define MTK_AUD_TOP_AUD_INTBUS_SHIFT    0u
#define MTK_AUD_TOP_AUD_INTBUS_MASK     (0x3u << 0)
#define MTK_AUD_TOP_AUD_INTBUS_PDN      (1u << 7)
#define MTK_AUD_TOP_AUD_INTBUS_UPD1     (1u << 1)

#define MTK_AUD_TOP_CLK_CFG_10          0x00B0u
#define MTK_AUD_TOP_CLK_CFG_10_SET      0x00B4u
#define MTK_AUD_TOP_CLK_CFG_10_CLR      0x00B8u
/* i2c_sel: lsb=8, width=2, pdn=15, upd1_bit=10 */
#define MTK_AUD_TOP_I2C_PDN             (1u << 15)
#define MTK_AUD_TOP_I2C_UPD1            (1u << 10)

#define MTK_AUD_TOP_CLK_CFG_12          0x00D0u
#define MTK_AUD_TOP_CLK_CFG_12_SET      0x00D4u
#define MTK_AUD_TOP_CLK_CFG_12_CLR      0x00D8u
/* aud_engen1_sel: lsb=0, w=2, pdn=7, upd1=17, parent 3=apll1_d8 (22.5792M) */
#define MTK_AUD_TOP_AUD_ENGEN1_SHIFT    0u
#define MTK_AUD_TOP_AUD_ENGEN1_MASK     (0x3u << 0)
#define MTK_AUD_TOP_AUD_ENGEN1_PDN      (1u << 7)
#define MTK_AUD_TOP_AUD_ENGEN1_UPD1     (1u << 17)
/* aud_engen2_sel: lsb=8, w=2, pdn=15, upd1=18, parent 3=apll2_d8 (24.576M) */
#define MTK_AUD_TOP_AUD_ENGEN2_SHIFT    8u
#define MTK_AUD_TOP_AUD_ENGEN2_MASK     (0x3u << 8)
#define MTK_AUD_TOP_AUD_ENGEN2_PDN      (1u << 15)
#define MTK_AUD_TOP_AUD_ENGEN2_UPD1     (1u << 18)

#define MTK_AUD_TOP_CLK_CFG_13          0x00E0u
#define MTK_AUD_TOP_CLK_CFG_13_SET      0x00E4u
#define MTK_AUD_TOP_CLK_CFG_13_CLR      0x00E8u
/* aud_1_sel: lsb=0, w=1, pdn=7, upd1=21, parent 1=apll1_ck */
#define MTK_AUD_TOP_AUD_1_SHIFT         0u
#define MTK_AUD_TOP_AUD_1_MASK          (0x1u << 0)
#define MTK_AUD_TOP_AUD_1_PDN           (1u << 7)
#define MTK_AUD_TOP_AUD_1_UPD1          (1u << 21)
/* aud_2_sel: lsb=8, w=1, pdn=15, upd1=22, parent 1=apll2_ck */
#define MTK_AUD_TOP_AUD_2_SHIFT         8u
#define MTK_AUD_TOP_AUD_2_MASK          (0x1u << 8)
#define MTK_AUD_TOP_AUD_2_PDN           (1u << 15)
#define MTK_AUD_TOP_AUD_2_UPD1          (1u << 22)

#define MTK_AUD_TOP_CLK_CFG_15          0x0100u
#define MTK_AUD_TOP_CLK_CFG_15_SET      0x0104u
#define MTK_AUD_TOP_CLK_CFG_15_CLR      0x0108u
/* audio_h_sel: lsb=0, w=2, pdn=7, upd1=29, parent 3=apll2_ck */
#define MTK_AUD_TOP_AUDIO_H_SHIFT       0u
#define MTK_AUD_TOP_AUDIO_H_MASK        (0x3u << 0)
#define MTK_AUD_TOP_AUDIO_H_PDN         (1u << 7)
#define MTK_AUD_TOP_AUDIO_H_UPD1        (1u << 29)

/* ==================== GPIO (0x10005000, pinctrl-mt6789.c) ==================== */
#define MTK_AUD_GPIO_DIR_BASE           0x0000u  /* + (pin/32)*0x10, bit (pin%32) */
#define MTK_AUD_GPIO_DOUT_BASE          0x0100u  /* + (pin/32)*0x10, bit (pin%32) */
#define MTK_AUD_GPIO_DIN_BASE           0x0200u  /* + (pin/32)*0x10, bit (pin%32) */
#define MTK_AUD_GPIO_MODE_BASE          0x0300u  /* + (pin/8)*0x10, 4-bit field at (pin%8)*4 */

/* Verified MT6789 Audio & I2C6 GPIOs */
#define MTK_AUD_GPIO_AUHPR_SPK_SW       15u   /* Mode 0, OUT, LOW for speaker path */
#define MTK_AUD_GPIO_EXTAMP_EN          49u   /* Mode 0, OUT, HIGH for external speaker amps */
#define MTK_AUD_GPIO_USB_HP_SW          53u   /* Mode 0, OUT, LOW for speaker path */
#define MTK_AUD_GPIO_SCL6               142u  /* Mode 1 = SCL6 */
#define MTK_AUD_GPIO_SDA6               143u  /* Mode 1 = SDA6 */
#define MTK_AUD_GPIO_AUD_CLK_MOSI       169u  /* Mode 1 = AUD_CLK_MOSI */
#define MTK_AUD_GPIO_AUD_SYNC_MOSI      170u  /* Mode 1 = AUD_SYNC_MOSI */
#define MTK_AUD_GPIO_AUD_DAT_MOSI0      171u  /* Mode 1 = AUD_DAT_MOSI0 */
#define MTK_AUD_GPIO_AUD_DAT_MOSI1      172u  /* Mode 1 = AUD_DAT_MOSI1 */
#define MTK_AUD_GPIO_AUD_CLK_MISO       173u  /* Mode 1 = AUD_CLK_MISO (0.dts 0xAD01) */
#define MTK_AUD_GPIO_AUD_SYNC_MISO      174u  /* Mode 1 = AUD_SYNC_MISO */
#define MTK_AUD_GPIO_AUD_DAT_MISO0      175u  /* Mode 1 = AUD_DAT_MISO0 (0.dts 0xAF01) */
#define MTK_AUD_GPIO_AUD_DAT_MISO1      176u  /* Mode 1 = AUD_DAT_MISO1 (0.dts 0xB001) */

/* Disjoint Audio SRAM ring buffer partitions strictly within Mode-0 0x9C00 (39 KiB) @ 0x11212000 */
#define MTK_AUD_DL_SRAM_OFFSET          0x00000000u
#define MTK_AUD_DL_SRAM_MAX             0x00005000u  /* 20 KiB DL1 playback (0x0000..0x4FFF) */
#define MTK_AUD_UL_SRAM_OFFSET          0x00005000u
#define MTK_AUD_UL_SRAM_MAX             0x00004000u  /* 16 KiB VUL12 capture (0x5000..0x8FFF < 0x9C00) */

/* ==================== MT6789 AFE Registers (0x11210000) ==================== */
#define MTK_AUD_AFE_AUDIO_TOP_CON0          0x0000u
#define MTK_AUD_AFE_TOP_CON0_PDN_AFE        (1u << 2)
#define MTK_AUD_AFE_TOP_CON0_PDN_22M        (1u << 8)
#define MTK_AUD_AFE_TOP_CON0_PDN_24M        (1u << 9)
#define MTK_AUD_AFE_TOP_CON0_PDN_APLL2_TUN  (1u << 18)
#define MTK_AUD_AFE_TOP_CON0_PDN_APLL1_TUN  (1u << 19)
#define MTK_AUD_AFE_TOP_CON0_PDN_ADC        (1u << 24)  /* clk-mt6789-audiosys.ko afe_adc */
#define MTK_AUD_AFE_TOP_CON0_PDN_DAC        (1u << 25)
#define MTK_AUD_AFE_TOP_CON0_PDN_DAC_PREDIS (1u << 26)
#define MTK_AUD_AFE_TOP_CON0_AHB_IDLE_EXT   (1u << 29)

#define MTK_AUD_AFE_DAC_CON0                0x0010u
#define MTK_AUD_AFE_DAC_CON0_AFE_ON         (1u << 0)
#define MTK_AUD_AFE_DAC_MON                 0x0018u
#define MTK_AUD_AFE_DAC_MON_AFE_ON_RETM     (1u << 0)

#define MTK_AUD_AFE_CONN3                   0x002Cu  /* ADDA DL CH1 input crossbar */
#define MTK_AUD_AFE_CONN4                   0x0030u  /* ADDA DL CH2 input crossbar */
#define MTK_AUD_AFE_I_DL1_CH1_BIT           (1u << 5)
#define MTK_AUD_AFE_I_DL1_CH2_BIT           (1u << 6)
#define MTK_AUD_AFE_CONN_24BIT              0x0048u
#define MTK_AUD_AFE_CONN_24BIT_1            0x0994u

#define MTK_AUD_AFE_DL1_CON0                0x004Cu
#define MTK_AUD_AFE_DL1_BASE_MSB            0x0050u
#define MTK_AUD_AFE_DL1_BASE                0x0054u
#define MTK_AUD_AFE_DL1_CUR_MSB             0x0058u
#define MTK_AUD_AFE_DL1_CUR                 0x005Cu
#define MTK_AUD_AFE_DL1_END_MSB             0x0060u
#define MTK_AUD_AFE_DL1_END                 0x0064u

#define MTK_AUD_AFE_DL1_MODE_SHIFT          24u
#define MTK_AUD_AFE_DL1_MINLEN_SHIFT        20u
#define MTK_AUD_AFE_DL1_PBUF_SHIFT          12u
#define MTK_AUD_AFE_DL1_MONO_BIT            (1u << 8)
#define MTK_AUD_AFE_DL1_NORMAL_MODE_BIT     (1u << 5)
#define MTK_AUD_AFE_DL1_HALIGN_BIT          (1u << 4)
#define MTK_AUD_AFE_DL1_HD_MODE_SHIFT       0u

#define MTK_AUD_AFE_ADDA_DL_SRC2_CON0       0x0108u
#define MTK_AUD_AFE_ADDA_DL_SRC2_CON1       0x010Cu
#define MTK_AUD_AFE_ADDA_UL_SRC_CON0        0x0114u  /* snd-soc-mt6789-afe.ko ADDA Capture */
#define MTK_AUD_AFE_ADDA_UL_SRC_CON1        0x0120u
#define MTK_AUD_AFE_ADDA_UL_DL_CON0         0x0124u
#define MTK_AUD_AFE_ADDA_UL_DL_AFE_ON       (1u << 0)
#define MTK_AUD_AFE_ADDA_UL_DL_FIFO_CLR     (1u << 28) /* invert=1: 0=enable UL FIFO */
#define MTK_AUD_AFE_UL_SRC_ON               (1u << 0)
#define MTK_AUD_AFE_UL_IIR_ON               (1u << 10)
#define MTK_AUD_AFE_UL_VOICE_MODE_SHIFT     17u       /* 0=8k, 1=16k, 2=32k, 3=48k */

/* ADDA UL IIR high-pass filter coefficients (mtk_dai_adda_hw_params 48 kHz) */
#define MTK_AUD_AFE_ADDA_IIR_COEF_02_01     0x0290u
#define MTK_AUD_AFE_ADDA_IIR_COEF_04_03     0x0294u
#define MTK_AUD_AFE_ADDA_IIR_COEF_06_05     0x0298u
#define MTK_AUD_AFE_ADDA_IIR_COEF_08_07     0x029Cu
#define MTK_AUD_AFE_ADDA_IIR_COEF_10_09     0x02A0u

/* VUL12 Uplink Capture DMA (snd-soc-mt6789-afe.ko memif_data[12]) */
#define MTK_AUD_AFE_VUL12_CON0              0x0374u
#define MTK_AUD_AFE_VUL12_BASE_MSB          0x0378u
#define MTK_AUD_AFE_VUL12_BASE              0x037Cu
#define MTK_AUD_AFE_VUL12_CUR_MSB           0x0380u
#define MTK_AUD_AFE_VUL12_CUR               0x0384u
#define MTK_AUD_AFE_VUL12_END_MSB           0x0388u
#define MTK_AUD_AFE_VUL12_END               0x038Cu
#define MTK_AUD_AFE_VUL12_MODE_SHIFT        24u
#define MTK_AUD_AFE_VUL12_MONO_BIT          (1u << 8)
#define MTK_AUD_AFE_VUL12_NORMAL_MODE_BIT   (1u << 5)
#define MTK_AUD_AFE_VUL12_HALIGN_BIT        (1u << 4)
#define MTK_AUD_AFE_VUL12_HD_MODE_SHIFT     0u

/* UL1 (VUL12) Crossbar (snd-soc-mt6789-afe.ko memif_ul1_ch1/ch2_mix) */
#define MTK_AUD_AFE_CONN_UL1_CH1            0x0470u
#define MTK_AUD_AFE_CONN_UL1_CH2            0x0474u
#define MTK_AUD_AFE_I_ADDA_UL_CH1_BIT       (1u << 3)
#define MTK_AUD_AFE_I_ADDA_UL_CH2_BIT       (1u << 4)

#define MTK_AUD_AFE_DL2_INPUT_MODE_SHIFT    28u
#define MTK_AUD_AFE_DL2_OUTPUT_SEL_SHIFT    24u
#define MTK_AUD_AFE_DL2_MUTE_CH1_OFF        (1u << 12)
#define MTK_AUD_AFE_DL2_MUTE_CH2_OFF        (1u << 11)
#define MTK_AUD_AFE_DL2_VOICE_MODE          (1u << 5)
#define MTK_AUD_AFE_DL2_GAIN_ON             (1u << 1)
#define MTK_AUD_AFE_DL2_SRC_ON              (1u << 0)
#define MTK_AUD_AFE_ADDA_DL_GAIN_NORMAL     0xF74Fu
#define MTK_AUD_AFE_ADDA_DL_GAIN_MUTE       0x0000u

#define MTK_AUD_AFE_SINEGEN_CON2            0x01DCu
#define MTK_AUD_AFE_SINEGEN_CON0            0x01F0u
#define MTK_AUD_AFE_SINEGEN_LOOPBACK_MASK   0x3Fu
#define MTK_AUD_AFE_SINEGEN_O3O4_ADDA_DL    0x04u  /* Inner loopback to O3/O4 (ADDA DL) */
#define MTK_AUD_AFE_SINEGEN_DISABLE_MODE    0x3Fu
#define MTK_AUD_AFE_SINEGEN_DAC_EN          (1u << 26)

#define MTK_AUD_AFE_ADDA_PREDIS_CON0        0x0260u
#define MTK_AUD_AFE_ADDA_PREDIS_CON1        0x0264u

#define MTK_AUD_AFE_IRQ_MCU_CON1            0x02E4u
#define MTK_AUD_AFE_IRQ_MCU_CNT0            0x0300u
#define MTK_AUD_AFE_IRQ0_MCU_CNT_MON        0x0310u
#define MTK_AUD_AFE_IRQ_MCU_CON0            0x03A0u
#define MTK_AUD_AFE_IRQ_MCU_STATUS          0x03A4u
#define MTK_AUD_AFE_IRQ_MCU_CLR             0x03A8u
#define MTK_AUD_AFE_IRQ_MCU_CNT1            0x03ACu  /* irq_data[1] for VUL12 capture */
#define MTK_AUD_AFE_IRQ_MCU_EN              0x03B4u
#define MTK_AUD_AFE_IRQ0_BIT                (1u << 0)
#define MTK_AUD_AFE_IRQ1_BIT                (1u << 1)
#define MTK_AUD_AFE_IRQ1_MODE_SHIFT         4u
#define MTK_AUD_AFE_IRQ_CNT_MASK            0x3FFFFu

#define MTK_AUD_AFE_APLL1_TUNER_CFG         0x03F0u
#define MTK_AUD_AFE_APLL2_TUNER_CFG         0x03F4u
#define MTK_AUD_AFE_APLL1_TUNER_VAL         0x0432u
#define MTK_AUD_AFE_APLL2_TUNER_VAL         0x0434u

#define MTK_AUD_AFE_MEMIF_CON0              0x08CCu
#define MTK_AUD_AFE_MEMIF_CPU_HD_ALIGN      (1u << 1)
#define MTK_AUD_AFE_MEMIF_CPU_COMPACT       (1u << 2)

#define MTK_AUD_AFE_ADDA_DL_SDM_DCCOMP_CON      0x0C50u
#define MTK_AUD_AFE_SDM_ATTGAIN_MASK            0x3Fu
#define MTK_AUD_AFE_SDM_ATTGAIN_NORMAL          0x1Du
#define MTK_AUD_AFE_SDM_USE_3RD_BIT             (1u << 28)

#define MTK_AUD_AFE_ADDA_DL_SDM_DITHER_CON      0x0C70u
#define MTK_AUD_AFE_SDM_DITHER_64TAP_EN         (1u << 20)

#define MTK_AUD_AFE_ADDA_DL_SDM_AUTO_RESET_CON  0x0C74u
#define MTK_AUD_AFE_SDM_USE_NEW_2ND_BIT         (1u << 28)
#define MTK_AUD_AFE_SDM_AUTO_RESET_ON           (1u << 31)
#define MTK_AUD_AFE_SDM_AUTO_RESET_THRESH       0x00190000u

#define MTK_AUD_AFE_HD_ENGEN_ENABLE         0x0DD0u
#define MTK_AUD_AFE_HD_ENGEN_22M_ON         (1u << 0)
#define MTK_AUD_AFE_HD_ENGEN_24M_ON         (1u << 1)

#define MTK_AUD_AFE_ADDA_MTKAIF_CFG0        0x0E00u
#define MTK_AUD_AFE_ADDA_MTKAIF_RX_CFG0     0x0E20u  /* Protocol 1 AMIC RX = 0 */
#define MTK_AUD_AFE_AUD_PAD_TOP             0x0E40u

#define MTK_AUD_AFE_AGENT_ON                0x1B00u
#define MTK_AUD_AFE_AGENT_ON_SET            0x1B04u
#define MTK_AUD_AFE_AGENT_ON_CLR            0x1B08u
#define MTK_AUD_AFE_AGENT_DL1_BIT           (1u << 4)
#define MTK_AUD_AFE_AGENT_VUL12_BIT         (1u << 31) /* memif_data[12] enable_shift=31 */

/* Sample rate codes (mt6789-afe-pcm.c & mt6789-dai-adda.c) */
#define MTK_AUD_AFE_GEN_RATE_8K             0u
#define MTK_AUD_AFE_GEN_RATE_16K            4u
#define MTK_AUD_AFE_GEN_RATE_32K            8u
#define MTK_AUD_AFE_GEN_RATE_44K            9u
#define MTK_AUD_AFE_GEN_RATE_48K            10u

#define MTK_AUD_AFE_ADDA_RATE_8K            0u
#define MTK_AUD_AFE_ADDA_RATE_16K           3u
#define MTK_AUD_AFE_ADDA_RATE_32K           6u
#define MTK_AUD_AFE_ADDA_RATE_44K           7u
#define MTK_AUD_AFE_ADDA_RATE_48K           8u

/* ==================== MT6366 PMIC Codec Registers (via PWRAP) ==================== */
#define MT6366_GPIO_DIR0            0x0088u
#define MT6366_GPIO_MODE2           0x00D8u
#define MT6366_GPIO_MODE2_SET       0x00DAu
#define MT6366_GPIO_MODE2_CLR       0x00DCu
#define MT6366_GPIO_MODE3           0x00DEu
#define MT6366_GPIO_MODE3_SET       0x00E0u
#define MT6366_GPIO_MODE3_CLR       0x00E2u
#define MT6366_TOP_CKPDN_CON0       0x010Cu
#define MT6366_DCXO_CW14            0x07ACu
#define MT6366_LDO_VAUD28_CON0      0x1AC4u

#define MT6366_AUD_TOP_CKPDN_CON0   0x220Cu
#define MT6366_AUDNCP_CLKDIV_CON0   0x223Au
#define MT6366_AUDNCP_CLKDIV_CON1   0x223Cu
#define MT6366_AUDNCP_CLKDIV_CON2   0x223Eu
#define MT6366_AUDNCP_CLKDIV_CON3   0x2240u
#define MT6366_AUDNCP_CLKDIV_CON4   0x2242u
#define MT6366_AFE_UL_DL_CON0       0x2288u
#define MT6366_AFE_DL_SRC2_CON0_L   0x228Au
#define MT6366_AFE_UL_SRC_CON0_H    0x228Cu  /* snd-soc-mt6366.ko AMIC UL SRC */
#define MT6366_AFE_UL_SRC_CON0_L    0x228Eu
#define MT6366_AFE_TOP_CON0         0x2290u
#define MT6366_AUDIO_TOP_CON0       0x2292u
#define MT6366_AFUNC_AUD_CON0       0x2296u
#define MT6366_AFUNC_AUD_CON2       0x229Au
#define MT6366_AFE_MTKAIF_CFG0      0x22B4u  /* MTKAIF Protocol 1 = 0x0000 */
#define MT6366_AFE_SGEN_CFG0        0x22C0u
#define MT6366_AFE_SGEN_CFG1        0x22C2u
#define MT6366_AFE_DCCLK_CFG0       0x22C6u  /* mt6358_amic_enable ADC chopper/DCCLK */
#define MT6366_AFE_DCCLK_CFG1       0x22C8u  /* mt6358_amic_enable resync bypass 0x0100 */
#define MT6366_AFE_MTKAIF_TX_CFG    0x22CCu  /* Enable: 0x3100, Disable: 0x3000 */

#define MT6366_AUDENC_ANA_CON0      0x2388u  /* L PGA & ADC (AIN2 Main Mic) */
#define MT6366_AUDENC_ANA_CON1      0x238Au  /* R PGA & ADC (AIN0 Sub Mic) */
#define MT6366_AUDENC_ANA_CON3      0x238Eu  /* ADC supply init */
#define MT6366_AUDENC_ANA_CON6      0x2394u
#define MT6366_AUDENC_ANA_CON9      0x239Au  /* MICBIAS0 (powers AIN0 & AIN2) */
#define MT6366_AUDENC_ANA_CON10     0x239Cu  /* MICBIAS1 */
#define MT6366_AUDENC_ANA_CON11     0x239Eu  /* Codec probe analog bias (mt6358_codec_probe 0x0400) */
#define MT6366_AUDENC_ANA_CON12     0x23A0u  /* ADC L/R saturation status */

/* MT6366 AMIC PGA input mux (pga_mux_map_value) & gain (0..4 = 0/+6/+12/+18/+24 dB) */
#define MT6366_PGA_MUX_NONE         0u
#define MT6366_PGA_MUX_AIN0         1u       /* Sub/Back Mic (R) */
#define MT6366_PGA_MUX_AIN1         2u       /* Headset Mic */
#define MT6366_PGA_MUX_AIN2         3u       /* Main Mic (L) */
#define MT6366_MIC_PGA_GAIN_0DB     0u
#define MT6366_MIC_PGA_GAIN_6DB     1u
#define MT6366_MIC_PGA_GAIN_12DB    2u
#define MT6366_MIC_PGA_GAIN_18DB    3u
#define MT6366_MIC_PGA_GAIN_24DB    4u

#define MT6366_AUDDEC_ANA_CON0      0x2408u
#define MT6366_AUDDEC_ANA_CON1      0x240Au
#define MT6366_AUDDEC_ANA_CON2      0x240Cu
#define MT6366_AUDDEC_ANA_CON3      0x240Eu
#define MT6366_AUDDEC_ANA_CON4      0x2410u
#define MT6366_AUDDEC_ANA_CON5      0x2412u
#define MT6366_AUDDEC_ANA_CON6      0x2414u
#define MT6366_AUDDEC_ANA_CON7      0x2416u
#define MT6366_AUDDEC_ANA_CON8      0x2418u
#define MT6366_AUDDEC_ANA_CON9      0x241Au
#define MT6366_AUDDEC_ANA_CON10     0x241Cu
#define MT6366_AUDDEC_ANA_CON11     0x241Eu
#define MT6366_AUDDEC_ANA_CON12     0x2420u
#define MT6366_AUDDEC_ANA_CON13     0x2422u
#define MT6366_AUDDEC_ANA_CON14     0x2424u
#define MT6366_AUDDEC_ANA_CON15     0x2426u

#define MT6366_ZCD_CON0             0x2488u
#define MT6366_ZCD_CON1             0x248Au  /* LOL gain */
#define MT6366_ZCD_CON2             0x248Cu  /* HPL/HPR gain */
#define MT6366_ZCD_CON3             0x248Eu  /* HS gain */

/* MT6366 analog gain index (mt6358.c): 0=+8dB, 8=0dB, 18=-10dB, 0x1F=-40dB (mute) */
#define MT6366_DL_GAIN_8DB          0u
#define MT6366_DL_GAIN_0DB          8u
#define MT6366_DL_GAIN_N10DB        18u
#define MT6366_DL_GAIN_MUTE         0x1Fu
#define MT6366_DL_GAIN_REG_MASK     0x0F9Fu
#define MT6366_PACK_ZCD_GAIN(idx)   ((uint16_t)((((idx) & 0x1Fu) << 7) | ((idx) & 0x1Fu)))

/* ==================== Dual Awinic Smart PAs (I2C6 0x1101A000) ==================== */
#define AW87559_ADDR_LEFT           0x58u  /* 7-bit I2C addr */
#define AW87559_ADDR_RIGHT          0x59u  /* 7-bit I2C addr */
#define AW87559_REG_CHIPID          0x00u
#define AW87559_REG_SYSCTRL         0x01u
#define AW87559_REG_DELAY_OPCODE    0xFEu  /* aw87xxx_dev_reg_update delay ms */
#define AW87559_EXPECT_CHIPID       0x5Au  /* AW87559 (stock aw87xxx_acf.bin) */
#define AW87391_EXPECT_CHIPID       0xC1u  /* AW87391/AW87392 (verified live MT6789 silicon) */
#define AW87XXX_SOFTRST_VAL         0xAAu  /* aw87xxx_pid_{5a,c1}_softrst_access = {0x00,0xAA} */
#define AW87391_REG_CP              0x02u  /* Charge pump OVP [3:0] */
#define AW87391_REG_PAG             0x03u  /* PA gain [2:0] */
#define AW87391_REG_ESD_CHECK       0x64u  /* aw87xxx_dev_init C1 ESD reg (expected 0x0A) */
#define AW87391_SYSCTRL_SPK_ON      0x3Fu  /* ADAP|2X|EN_SPK|EN_PA|EN_CP|EN_SW */
#define AW87559_MUSIC_PAIR_COUNT    40u

/* MT6983-compatible I2C6 PIO register offsets (verified live on MT6789 TypecIdentityCheck) */
#define MTK_AUD_I2C_DATA                    0x00u
#define MTK_AUD_I2C_IRQ_MASK                0x08u
#define MTK_AUD_I2C_IRQ_STATUS              0x0Cu
#define MTK_AUD_I2C_CONTROL                 0x10u
#define MTK_AUD_I2C_WRITE_LEN               0x14u
#define MTK_AUD_I2C_TRANSACTIONS            0x18u
#define MTK_AUD_I2C_START                   0x24u
#define MTK_AUD_I2C_FIFO_CLEAR              0x38u
#define MTK_AUD_I2C_READ_LEN                0x44u
#define MTK_AUD_I2C_SLAVE_ADDR1             0x94u
#define MTK_AUD_I2C_FIFO_STAT               0xF4u
#define MTK_AUD_I2C_DONE_BIT                0x01u
#define MTK_AUD_I2C_ERROR_BITS              0x0Eu
#define MTK_AUD_I2C_IRQ_BITS                0x0Fu
#define MTK_AUD_I2C_DIR_RESTART             0x12u
#define MTK_AUD_I2C_CTRL_XFER_MASK          0x0316u

/* PWRAP SWINF2 offsets (0x10026000) */
#define MT6366_PWRAP_SWINF2_CMD            0x0880u
#define MT6366_PWRAP_SWINF2_WDATA          0x0884u
#define MT6366_PWRAP_SWINF2_RDATA          0x0894u
#define MT6366_PWRAP_SWINF2_VLDCLR         0x08A4u
#define MT6366_PWRAP_SWINF2_STATUS         0x08A8u
#define MT6366_PWRAP_CMD_WRITE_BIT         0x20000000u

#endif /* MTK_AUDIO_REGS_H_ */
