# SAN_Device_Itel_P13001L

Official **RennsProject SAN I** UEFI Device Tree & **Device ACPI Tree** reference repository for the **itel VistaTab 30 Pro** (`itel/p13001l`, MediaTek MT6789 / Helio G99, 8 GiB LPDDR4X, UFS).

Use this repository directly to build SAN I UEFI firmware for `itel/p13001l`, or use it as a **complete real-world reference** when porting your own MediaTek ARM64 device following the **[SAN UEFI Utility Documentation](https://ahsanihlwn.github.io/SAN_UEFI_Utility/)**.

---

## Repository Structure

```text
SAN_Device_Itel_P13001L/
├── board.sancfg              # Board identity, DRAM/FD layout, GOP, UI v2, SMBIOS, LK contract
├── efi_modules.sancfg        # Declarative 31-module DXE / ACPI / UFS manifest (LIFO-safe)
├── winpe_drivers.sancfg      # Windows 11 ARM64 driver kit manifest (9 boot_critical + 6 full_os)
├── MemoryMap/
│   └── README.md             # Dynamic LK FDT memory map & reserved carveout contract
└── Acpi/
    ├── ACPI_TREE.md          # Complete \_SB ACPI namespace diagram + disjoint MMIO/IRQ table
    ├── DSDT.asl              # Verified non-S0ix baseline DSDT (8x PSCI CPUs CP00..CP07)
    ├── MtkUfshci.asl         # UFSHCI Storage (MTKU0001)
    ├── MaliGpu.asl           # Mali-G57 base GPU SSDT (SANI0004)
    ├── MaliGpuDisplay.asl    # ARM Mali-G57 MC2 + DISP + FHCTL (SANI0062)
    ├── DisplayPower.asl      # DISP PWM Backlight & Physical Buttons (SANI000B)
    ├── FocalTechTouch.asl    # FocalTech FT8205 SPI Touch & Pen (SANI0001)
    ├── Battery.asl           # MT6366 PMIC PWRAP + SC89890H Charger (SANI0005)
    ├── Audio.asl             # MT6366 + AW87391 Quad Speakers & Mic (SANI0008)
    ├── CamSys.asl            # ISP6s Dual Camera HI1333 + S5K4HAYX (SANI000E)
    ├── UsbHost.asl           # MUSB20 USB 2.0 Host / Auto-OTG (SANI000A)
    ├── ConnSysWifi.asl       # MT6631 ConnSys Wi-Fi Gen4m (SANI0007)
    ├── ConnSysBt.asl         # MT6631 ConnSys Bluetooth 5.4 (SANI0006)
    ├── Modem.asl             # Gen97 Dual-SIM 4G LTE Modem (SANI0009)
    ├── Ftpm.asl              # TrustKernel S-EL1 Hardware fTPM 2.0 (MSFT0101)
    ├── CpuFreq.asl           # big.LITTLE CPU Frequency Governor (SANI000D)
    └── GpuThermalSensor.asl  # LVTS Thermal Sensor (SANI0063)
```

---

## Live Hardware Verification Status (Windows 11 ARM64 Build 26100)

All **15/15 active ACPI subsystems** and **8/8 ARM64 CPU cores** are natively verified (`Status: Started` in live `pnputil /enum-devices /bus ACPI`):

| Subsystem | Controller / Hardware | ACPI `_HID` | Status |
|---|---|---|---|
| **CPU & SMP** | 6× Cortex-A55 + 2× Cortex-A76 (EL2 No-GZ LK) | `ACPI0007` (`CP00..CP07`) | **Verified (8/8 cores)** |
| **Storage** | MediaTek MT6789 UFSHCI (4 KiB sectors, nested GPT) | `MTKU0001` | **Verified** |
| **GPU & Display** | ARM Mali-G57 MC2 + DISP OVL0/DSI0 + FHCTL | `SANI0062` / `SANI0004` | **Verified** |
| **Backlight & Buttons** | MT6789 DISP PWM & Power/Volume Buttons | `SANI000B` | **Verified** |
| **Touchscreen & Pen** | FocalTech FT8205 SPI (volatile SRAM FW via UEFI) | `SANI0001` | **Verified** |
| **Pogo Dock** | MID UART Magnetic Keyboard & Trackpad | `ROOT\MIDUARTPOGO` | **Verified** |
| **Battery & Charger** | MT6366 PMIC PWRAP + Southchip SC89890H | `SANI0005` | **Verified** |
| **Audio & Mic** | MT6366 Codec + AW87391 Quad Speakers + Dual Mic | `SANI0008` | **Verified** |
| **Dual Camera** | ISP6s (`HI1333` Rear + `S5K4HAYX` Front, 30 fps) | `SANI000E` | **Verified** |
| **USB Host & Auto-OTG** | MUSB20 USB 2.0 Host + AW35615 Type-C DRP | `SANI000A` | **Verified** |
| **Wi-Fi** | MediaTek MT6631 ConnSys Wi-Fi Gen4m | `SANI0007` | **Verified** |
| **Bluetooth** | MediaTek MT6631 ConnSys Bluetooth 5.4 | `SANI0006` | **Verified** |
| **Cellular Modem** | MT6789 Gen97 Dual-SIM DSSA 4G LTE (MbbCx) | `SANI0009` | **Verified** |
| **Hardware TPM 2.0** | TrustKernel S-EL1 CRB fTPM 2.0 | `MSFT0101` | **Verified** |
| **Thermal & CPUFreq** | MT6789 LVTS Thermal + big.LITTLE DVFS Governor | `SANI0063` / `SANI000D` | **Verified** |

See **[Acpi/ACPI_TREE.md](Acpi/ACPI_TREE.md)** for the full `\_SB` diagram, disjoint MMIO/IRQ contract, and LIFO `ReadyToBoot` rules.

---

## Quickstart: Using This Device Tree with `SAN_UEFI`

1. Clone this repository directly into your `SAN_UEFI` workspace under `device/itel/p13001l`:
   ```bash
   git clone https://github.com/ahsanihlwn/SAN_Device_Itel_P13001L.git SAN_UEFI/device/itel/p13001l
   ```
2. Select it in the top-level `SAN_UEFI/board.sancfg`:
   ```toml
   [board]
   device_tree = "device/itel/p13001l"
   maintainer  = "YourName"
   ```
3. Provide your locally compiled ACPI DXEs (from **[MT6789_ACPI](https://github.com/ahsanihlwn/MT6789_ACPI)**) and locally extracted proprietary volatile firmware blobs (`PrivateTouchPayload.bin`, `PrivateConnSys1d1.bin` — never distributed here).
4. Validate and build `boot-SAN-I-p13001l.img`:
   ```bash
   python3 SAN_UEFI/san.py validate
   python3 SAN_UEFI/san.py build-uefi --revision 052
   ```

---

## Related Official Repositories

- **Porting Guide & Docs:** [SAN UEFI Utility](https://ahsanihlwn.github.io/SAN_UEFI_Utility/)
- **Common MT6789 ACPI Source:** [MT6789_ACPI](https://github.com/ahsanihlwn/MT6789_ACPI)
- **Common MT6789 Windows 11 ARM64 Drivers:** [MT6789_Windows_Drivers](https://github.com/ahsanihlwn/MT6789_Windows_Drivers)
- **ARM Mali-G57 MC2 WDDM GPU Driver:** [mt6789-mali-winarm64](https://github.com/ahsanihlwn/mt6789-mali-winarm64)
- **PC Windows 11 ARM64 Deployment Suite:** [SAN_I_Tools](https://github.com/ahsanihlwn/SAN_I_Tools)

---

## Legal & Safety Notice

This repository contains **zero proprietary vendor firmware binaries**, **zero private signing keys**, and **zero per-device calibration/IMEI data**. Always back up your stock `boot_a` / `lk_a` / `nvram` / `nvdata` partitions before flashing any UEFI firmware.
