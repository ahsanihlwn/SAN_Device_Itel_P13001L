/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 PMIC Wrapper SWINF2 (0x10026000) and I2C5 (0x11017000)
 * MMIO resources for Windows ARM64 Battery Miniclass & SC89890H Charger driver.
 * Sources: MT6789/vendor_boot/dtb/0.dts (/soc/pwrap@10026000, /soc/i2c@11017000).
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkBAT0 ", 1)
{
    Scope (\_SB)
    {
        Device (BAT0)
        {
            Name (_HID, "SANI0005")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x10026000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x11017000, 0x00001000)
            })
        }
    }
}
