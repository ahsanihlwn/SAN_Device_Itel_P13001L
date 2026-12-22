# Memory Map Contract — itel VistaTab 30 Pro (`itel/p13001l`, MT6789)

This board uses **`memory_map_mode = "dynamic_fdt"`** in `board.sancfg`, which dynamically derives DRAM banks, reserved EMI/TEE carveouts, and framebuffer addresses directly from the live MediaTek LK Flattened Device Tree (FDT) passed in `X0` at boot.

## Verified Dynamic Layout Summary

| Region | Physical Base | Size | Purpose |
|---|---:|---:|---|
| System DRAM Window | `0x40000000` | `0x200000000` (8 GiB) | Full LPDDR4X memory range |
| UEFI FD (`UEFI.fd`) | `0x52000000` | `0x00700000` (7 MiB) | BootShim relocation target (`PrePi` + LZMA `FVMAIN`) |
| BootInfo Handoff | `0x52700000` | `0x00010000` (64 KiB) | BootShim -> PrePi FDT/framebuffer descriptor |
| PrePi Stack | `0x52710000` | `0x00040000` (256 KiB) | Early EL2 boot stack |
| Exception Vectors | `0x52750000` | `0x00010000` (64 KiB) | AArch64 vector table |
| UEFI Memory Pool | `0x52800000` | `0x07800000` (120 MiB) | Early DXE allocator pool |
| SoC MMIO Aperture | `0x0C000000` | `0x14000000` | MT6789 GICv3, UART, SPI, I2C, UFS, DISP, Mali, ConnSys, Modem |

> **Porting note:** Never hardcode static DRAM banks if your MediaTek LK already supplies accurate `/memory` and `/reserved-memory` nodes in FDT; doing so risks overwriting TF-A BL31, TrustKernel S-EL1 TEE (`0x70000000`), or ConnSys/Modem EMI buffers.
