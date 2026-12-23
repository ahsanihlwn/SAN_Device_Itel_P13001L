/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 / itel VistaTab 30 Pro (P13001L) MID UART Magnetic Pogo
 * Keyboard & Trackpad Dock ACPI SSDT for Windows 11 ARM64 KMDF 1.33 + VHF driver
 * (ACPI\SANI000F, \_SB.POGO -> MidUartPogoDock.sys).
 *
 * Strictly disjoint from all existing SAN I ACPI devices:
 *   - UART2 MMIO 0x11004000 (4 KiB) is not claimed by any other ACPI table.
 *   - Pre-boot UART2 115200 8N1 setup, clock gate (ifrao_uart2), and GPIO
 *     dock_in (GPIO 10) / dock_bus (GPIO 38) power control are handled in UEFI
 *     by PogoKeyboardDxe before ExitBootServices (GPIO 0x10005000 stays owned
 *     exclusively by \_SB.WCN0 to prevent CM_PROB_CONFLICT Code 12).
 *
 * Sources:
 *   - vendor_boot/dtb/0.dts (/soc/serial@11004000, mediatek,mid_docking)
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkPOGO ", 1)
{
    Scope (\_SB)
    {
        Device (POGO)
        {
            Name (_HID, "SANI000F")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: MT6789 UART2 (0x11004000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x11004000, 0x00001000)
            })
        }
    }
}
