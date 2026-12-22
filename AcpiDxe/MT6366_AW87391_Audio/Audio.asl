/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 (MT6789 + MT6366 + dual AW87559) Audio ACPI SSDT
 * for Windows 11 ARM64 PortCls WaveRT driver (ACPI\SANI0008 -> MtkAw87391Audio.sys).
 *
 * Strictly disjoint from all existing SAN I ACPI devices:
 *   - SANI0001 (\_SB.TCH0): SPI0 0x1100A000
 *   - SANI0004 (\_SB.GPU0): Mali 0x13000000, IRQs 428..432
 *   - SANI0005 (\_SB.BAT0): PWRAP 0x10026000, I2C5 0x11017000
 *   - SANI0006 (\_SB.WCN0): BTIF 0x1100C000, ConnSys 0x18002000.., INFRACFG 0x10001000,
 *                           GPIO 0x10005000, SCPSYS 0x10006000, TOPRGU 0x10007000, IRQs 222, 440
 *   - SANI0007 (\_SB.WIF0): Wi-Fi WPDMA 0x18004000/0x3000, EMI 0x7E2F0000, IRQ 441
 *   - MUSB (0x11200000) / USB2 PHY (0x11F40000): untouched
 *
 * MT6366 PMIC codec registers are accessed via allowlisted IOCTL to \Device\Mtk6366Sc89890hBat0.
 * SCPSYS Audio PD, INFRACFG audio/I2C6 gates, and audio/I2C6 GPIOs are pre-configured
 * in UEFI prior to ExitBootServices.
 *
 * Sources: MT6789/vendor_boot/dtb/0.dts (afe@11210000, i2c@1101a000,
 *          imp_iic_wrap_c@1101b000, topckgen@10000000, apmixedsys@1000c000).
 */
#ifdef MT6789_AUDIO_APLL_WINDOWS
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkAUD0 ", 2)
#else
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkAUD0 ", 1)
#endif
{
    Scope (\_SB)
    {
        Device (AUD0)
        {
            Name (_HID, "SANI0008")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: MT6789 AFE Digital Audio Engine (0x11210000, 8 KiB) */
                Memory32Fixed (ReadWrite, 0x11210000, 0x00002000)
                /* 1: MT6789 On-Chip Audio SRAM (0x11212000, 52 KiB) */
                Memory32Fixed (ReadWrite, 0x11212000, 0x0000D000)
                /* 2: TOPCKGEN (0x10000000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x10000000, 0x00001000)
#ifdef MT6789_AUDIO_APLL_WINDOWS
                /* APLL tuner enable, tuner words, and APLL1/APLL2 block. */
                Memory32Fixed (ReadWrite, 0x1000C00C, 0x04)
                Memory32Fixed (ReadWrite, 0x1000C040, 0x08)
                Memory32Fixed (ReadWrite, 0x1000C318, 0x28)
#else
                /* Legacy APMIXEDSYS aperture. */
                Memory32Fixed (ReadWrite, 0x1000C000, 0x00001000)
#endif
                /* 4: I2C6 (0x1101A000, 4 KiB - dual AW87559 @ 0x58 & 0x59) */
                Memory32Fixed (ReadWrite, 0x1101A000, 0x00001000)
                /* 5: IMP_IIC_WRAP_C (0x1101B000, 4 KiB - I2C6 clock gate) */
                Memory32Fixed (ReadWrite, 0x1101B000, 0x00001000)
                /* MT6789 AFE_IRQ_MCU: GIC SPI 0xEA (234) + 32 = INTID 266 */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 266 }
            })
        }
    }
}
