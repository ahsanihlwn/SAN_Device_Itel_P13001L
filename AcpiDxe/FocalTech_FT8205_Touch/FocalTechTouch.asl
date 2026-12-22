/* Experimental MT6789-only, one-boot driver binding candidate.
 * The MMIO range is from the board's supplied DT, and the native EFI SPI
 * diagnostic accessed offsets only within it. The board driver polls: no IRQ,
 * GPIO or clock resource is asserted here. Do not publish this test ID as a
 * registered vendor ID. Never install unless board and resource ownership
 * have been verified by the calling EFI application. */
DefinitionBlock ("", "SSDT", 2, "MTK   ", "FT8205T", 1)
{
    Scope (\_SB)
    {
        Device (TCH0)
        {
            Name (_HID, "SANI0001")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x1100A000, 0x00000100)
            })
        }
    }
}
