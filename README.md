# SAN_Device_Itel_P13001L

Official **RennsProject SAN I** UEFI Device Tree, **Device ACPI Tree**, and **Board-Specific Driver Source** repository for the **itel VistaTab 30 Pro** (`itel/p13001l`, MediaTek MT6789, 8 GiB LPDDR4X, UFS).

Use this repository directly to build SAN I UEFI firmware and Windows 11 ARM64 drivers for `itel/p13001l`, or study it as a **complete real-world reference** when porting your own MediaTek ARM64 board following the **[SAN UEFI Utility Documentation](https://ahsanihlwn.github.io/SAN_UEFI_Utility/)**.

---

## Two-Layer Driver & ACPI Concept (How `winpe_drivers.sancfg` & `efi_modules.sancfg` Fit Together)

To keep code clean and reusable across MediaTek MT6789 boards, hardware support is strictly split into **two clean layers**:

| Layer | Repository | Contents |
|---|---|---|
| **1. Common SoC Layer (MT6789)** | [MT6789_ACPI](https://github.com/ahsanihlwn/MT6789_ACPI) · [MT6789_Windows_Drivers](https://github.com/ahsanihlwn/MT6789_Windows_Drivers) · [mt6789-mali-winarm64](https://github.com/ahsanihlwn/mt6789-mali-winarm64) | Reusable silicon blocks shared across MT6789 boards: CPU Topology, CPUFreq, LVTS Thermal, UFSHCI Storage (`SSD`), MUSB20 Host, DISP PWM, ARM Mali-G57 MC2 GPU (full native Direct3D 9–12, OpenGL/GLES 3.2, OpenCL 3.0, Vulkan 1.3), Hardware Video Codec (`VDEC`+`VENC`), MT6631 Wi-Fi/BT, ISP6s CamSys, Gen97 LTE Modem, TrustKernel fTPM 2.0 |
| **2. Board Layer (`itel/p13001l`)** | **This Repository (`SAN_Device_Itel_P13001L`)** | Board-specific `.sancfg` contracts (including SMBIOS Type 2/3 Tablet `0x1E` & S0ix) + full 18-table `Acpi/` tree + **board-specific UEFI ACPI DXE sources (`AcpiDxe/`)** + **board-specific Windows 11 ARM64 driver sources (`Drivers/`)**: FocalTech FT8205 Touch/Pen, MID UART Pogo Dock, MT6366 + SC89890H Battery/Charger, MT6366 + AW87391 Audio, HI1333 + S5K4HAYX Camera Sensors |

Together, Layer 1 + Layer 2 provide **100% of the source code** for all **17 Windows driver entries** listed in `winpe_drivers.sancfg` and all **ACPI DXE modules** listed in `efi_modules.sancfg`.

---

## Repository Structure

```text
SAN_Device_Itel_P13001L/
├── board.sancfg              # Board identity, DRAM/FD layout, GOP, UI v2, SMBIOS (Tablet 0x1E), LK contract
├── efi_modules.sancfg        # Declarative 32-module DXE / ACPI / UFS manifest (LIFO-safe)
├── winpe_drivers.sancfg      # Windows 11 ARM64 driver kit manifest (9 boot_critical + 8 full_os)
├── MemoryMap/
│   └── README.md             # Dynamic LK FDT memory map & reserved carveout contract
├── Acpi/                     # Complete Device ACPI Tree (18 iasl-verified .asl files + ACPI_TREE.md)
├── AcpiDxe/                  # Board-specific UEFI ACPI DXE C/INF sources (4 modules, 18 files)
│   ├── FocalTech_FT8205_Touch/
│   ├── MID_UART_PogoDock/
│   ├── MT6366_AW87391_Audio/
│   └── MT6366_SC89890H_Battery/
└── Drivers/                  # Board-specific Windows 11 ARM64 driver sources (5 modules, 93 files)
    ├── FocalTech_FT8205_Touch/
    ├── HI1333_S5K4HAYX_CameraSensors/
    ├── MID_UART_PogoDock/
    ├── MT6366_AW87391_Audio/
    └── MT6366_SC89890H_Battery/
```

---

## Live Hardware Verification Status (Windows 11 ARM64 Build 26100)

All **16/16 active ACPI subsystems**, **8/8 ARM64 CPU cores**, **Modern Standby (`S0ix`)** sleep/wake, and **native Windows 11 Tablet hardware identity** (SMBIOS Type 3 `MiscChassisTablet = 0x1E / 30` + Type 2 Baseboard + `FADT.Preferred_PM_Profile = 8` Slate) are natively verified on physical hardware:

| Subsystem | Controller / Hardware | ACPI `_HID` | Source Location | Status |
|---|---|---|---|---|
| **CPU, SMP & Power** | 6× Cortex-A55 + 2× Cortex-A76 (EL2 No-GZ LK, S0ix Modern Standby, SMBIOS Tablet `0x1E`) | `ACPI0007` (`CP00..CP07`) | `MT6789_ACPI` | **Verified (8/8 cores + S0ix)** |
| **Storage** | MediaTek MT6789 UFSHCI (`4Kn` nested GPT, reported as `SSD (UFS)`) | `MTKU0001` | `MT6789_Windows_Drivers` | **Verified** |
| **GPU & Display** | ARM Mali-G57 MC2 (Full Native Direct3D 9–12, OpenGL/GLES 3.2, OpenCL 3.0, Vulkan 1.3) + DISP OVL0/DSI0 + FHCTL | `SANI0062` / `SANI0004` | `mt6789-mali-winarm64` | **Verified** |
| **Hardware Video Codec** | MT6789 `VDEC` + `VENC` (KMDF + H.264 Media Foundation MFT) | `SANI0010` | `MT6789_Windows_Drivers` | **Verified** |
| **Backlight & Buttons** | MT6789 DISP PWM & Power/Volume Buttons (S0ix backlight sleep/wake) | `SANI000B` | `MT6789_Windows_Drivers` | **Verified** |
| **Touchscreen & Pen** | FocalTech FT8205 SPI (volatile SRAM FW via UEFI) | `SANI0001` | `Drivers/FocalTech_FT8205_Touch` | **Verified** |
| **Pogo Dock** | MID UART Magnetic Keyboard & Trackpad | `ROOT\MIDUARTPOGO` | `Drivers/MID_UART_PogoDock` | **Verified** |
| **Battery & Charger** | MT6366 PMIC PWRAP + Southchip SC89890H | `SANI0005` | `Drivers/MT6366_SC89890H_Battery` | **Verified** |
| **Audio & Mic** | MT6366 Codec + AW87391 Quad Speakers + Dual Mic | `SANI0008` | `Drivers/MT6366_AW87391_Audio` | **Verified** |
| **Dual Camera** | ISP6s (`HI1333` Rear + `S5K4HAYX` Front, 30 fps) | `SANI000E` | `MT6789_Windows_Drivers` + `Drivers/HI1333_S5K4HAYX_CameraSensors` | **Verified** |
| **USB Host & Auto-OTG** | MUSB20 USB 2.0 Host + AW35615 Type-C DRP | `SANI000A` | `MT6789_Windows_Drivers` | **Verified** |
| **Wi-Fi** | MediaTek MT6631 ConnSys Wi-Fi Gen4m | `SANI0007` | `MT6789_Windows_Drivers` | **Verified** |
| **Bluetooth** | MediaTek MT6631 ConnSys Bluetooth 5.4 | `SANI0006` | `MT6789_Windows_Drivers` | **Verified** |
| **Cellular Modem** | MT6789 Gen97 Dual-SIM DSSA 4G LTE (MbbCx) | `SANI0009` | `MT6789_Windows_Drivers` | **Verified** |
| **Hardware TPM 2.0** | TrustKernel S-EL1 CRB fTPM 2.0 | `MSFT0101` | `MT6789_ACPI` + Inbox `tpm.inf` | **Verified** |
| **Thermal & CPUFreq** | MT6789 LVTS Thermal + big.LITTLE DVFS Governor | `SANI0063` / `SANI000D` | `MT6789_Windows_Drivers` | **Verified** |

See **[Acpi/ACPI_TREE.md](Acpi/ACPI_TREE.md)** for the full `\_SB` diagram, disjoint MMIO/IRQ contract, and LIFO `ReadyToBoot` rules.

---

## Quickstart: Building with `SAN_UEFI`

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
3. Compile the common MT6789 + board ACPI DXEs and Windows ARM64 drivers from source (using [MT6789_ACPI](https://github.com/ahsanihlwn/MT6789_ACPI), [MT6789_Windows_Drivers](https://github.com/ahsanihlwn/MT6789_Windows_Drivers), [mt6789-mali-winarm64](https://github.com/ahsanihlwn/mt6789-mali-winarm64), and `./AcpiDxe` + `./Drivers`), and place locally extracted proprietary volatile firmware blobs (`PrivateTouchPayload.bin`, `PrivateConnSys1d1.bin`) under `LocalFirmware/`.
4. Validate and build `boot-SAN-I-p13001l.img`:
   ```bash
   python3 SAN_UEFI/san.py validate
   python3 SAN_UEFI/san.py build-uefi --revision 059
   ```

---

## Legal & Safety Notice

This repository contains **pure source code only** — **zero proprietary vendor firmware binaries**, **zero prebuilt `.sys`/`.efi`/`.cat` binaries**, **zero private signing keys**, and **zero per-device calibration/IMEI data**. Always back up your stock `boot_a` / `lk_a` / `nvram` / `nvdata` partitions before flashing any UEFI firmware.
