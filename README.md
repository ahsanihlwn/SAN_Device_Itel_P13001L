# SAN_Device_Itel_P13001L

Official **SAN UEFI I** (**SAN UEFI**, Generation **I** — by **RennsProject**) Device Tree, **Device ACPI Tree**, and **Windows 11 ARM64 Driver Source** repository for the **itel VistaTab 30 Pro** (`itel/p13001l`, MediaTek MT6789 / Helio G99, 8 GiB LPDDR4X, UFS).

Common MediaTek MT6789 SoC repositories are linked directly as **Git Submodules** under `vendor/` (single source of truth — zero duplicated code), so one recursive clone gives you the **complete ACPI DXE + Windows/WinPE driver source tree** matching `efi_modules.sancfg` and `winpe_drivers.sancfg`:

```bash
git clone --recurse-submodules https://github.com/ahsanihlwn/SAN_Device_Itel_P13001L.git
```

- **Full Porting & Installation Guide:** [https://ahsanihlwn.github.io/SAN_UEFI_Utility/](https://ahsanihlwn.github.io/SAN_UEFI_Utility/)

---

## Single-Source Two-Layer Architecture

| Layer | Location in Recursive Clone | Authoritative Repository | Contents |
|---|---|---|---|
| **1. Common SoC Layer (MT6789)** | `vendor/MT6789_ACPI/` · `vendor/MT6789_Windows_Drivers/` · `vendor/mt6789-mali-winarm64/` *(Git Submodules)* | [MT6789_ACPI](https://github.com/ahsanihlwn/MT6789_ACPI) · [MT6789_Windows_Drivers](https://github.com/ahsanihlwn/MT6789_Windows_Drivers) · [mt6789-mali-winarm64](https://github.com/ahsanihlwn/mt6789-mali-winarm64) | Shared MT6789 silicon blocks: CPU Topology (`DSDT`/`FADT`/`MADT`/`PPTT`/`GTDT`), CPUFreq, LVTS Thermal, UFSHCI Storage (`UfsAcpi` + `SSD`), MUSB20 Host, DISP PWM, ARM Mali-G57 MC2 GPU (`MaliDisplayAcpiDxe` + full native D3D 9/10/11, D3D12 in progress, OpenGL/GLES 3.2, OpenCL 3.0, Vulkan 1.3), Hardware Video Codec (`VDEC`+`VENC` + H.264 MFT), MT6631 Wi-Fi/BT, ISP6s CamSys, Gen97 LTE Modem, TrustKernel fTPM 2.0 |
| **2. Board Layer (`itel/p13001l`)** | Root of this repo (`Acpi/`, `AcpiDxe/`, `Drivers/`) | **This Repository (`SAN_Device_Itel_P13001L`)** | Board `.sancfg` manifests (including SMBIOS Type 2/3 Tablet `0x1E` & S0ix) + full 18-table `Acpi/` tree + board UEFI ACPI DXEs (`AcpiDxe/`, including `TouchBootDxe`) + board Windows 11 ARM64 drivers (`Drivers/`): FocalTech FT8205 Touch/Pen, MID UART Pogo Dock, MT6366 + SC89890H Battery/Charger, MT6366 + AW87391 Audio, HI1333 + S5K4HAYX Camera Sensors |

Together, a single `--recurse-submodules` clone contains **100% of the source code** for all **15 ACPI DXE / App providers** in `efi_modules.sancfg`, all **18 `.asl` tables** in `Acpi/`, and all **17 Windows/WinPE drivers** (`9 boot_critical + 8 full_os`) in `winpe_drivers.sancfg`.

---

## Repository Structure

```text
SAN_Device_Itel_P13001L/
├── .gitmodules               # Links common MT6789 repos into vendor/ (single source of truth)
├── board.sancfg              # Board identity, DRAM/FD layout, GOP, Setup UI, SMBIOS (Tablet 0x1E), LK contract
├── efi_modules.sancfg        # Declarative ACPI DXE / SSDT / core module manifest (LIFO-safe)
├── winpe_drivers.sancfg      # Complete 17-driver Windows/WinPE manifest (9 boot_critical + 8 full_os)
├── MemoryMap/
│   └── README.md             # Dynamic LK FDT memory map & reserved carveout contract
├── Acpi/                     # Complete Device ACPI Tree (18 iasl-verified .asl files + build_acpi.sh)
├── AcpiDxe/                  # Board-specific UEFI ACPI DXE sources (FocalTech TouchBootDxe + TouchAcpiDxe, Pogo, Audio, Battery)
├── P13001LPkg/               # Board EDK II boot package (BootShim, PrePi, LkHandoffDxe GOP, GicHandoffDxe, CpuDxe, 6-stage UFS AutoBoot, Fastboot, RamLoad)
├── Drivers/                  # Board-specific Windows 11 ARM64 driver sources (Touch, Pogo, Battery, Audio, Camera Sensors)
└── vendor/                   # Git Submodules (populated automatically by --recurse-submodules)
    ├── MT6789_ACPI/          # Common MT6789 ACPI .asl + EDK II DXE sources + Mt6789Pkg.dec (14 modules)
    ├── MT6789_Windows_Drivers/  # Common MT6789 Windows 11 ARM64 drivers & companion tools (12 modules)
    └── mt6789-mali-winarm64/ # Native ARM Mali-G57 MC2 WDDM 2.9 GPU driver
```

---

## Live Hardware Verification Status (Windows 11 ARM64 Build 26100)

All **16/16 active ACPI subsystems**, **8/8 ARM64 CPU cores**, **Modern Standby (`S0ix`)** sleep/wake, and **native Windows 11 Tablet hardware identity** (SMBIOS Type 3 `MiscChassisTablet = 0x1E / 30` + Type 2 Baseboard + `FADT.Preferred_PM_Profile = 8` Slate) are natively verified on physical hardware:

| Subsystem | Controller / Hardware | ACPI `_HID` | Source Location in Clone | Status |
|---|---|---|---|---|
| **CPU, SMP & Power** | 6× Cortex-A55 + 2× Cortex-A76 (EL2 No-GZ LK, S0ix Modern Standby, SMBIOS Tablet `0x1E`) | `ACPI0007` (`CP00..CP07`) | `vendor/MT6789_ACPI/MT6789_CPU_Topology` | **Verified (8/8 cores + S0ix)** |
| **Storage** | MediaTek MT6789 UFSHCI (`4Kn` nested GPT, reported as `SSD (UFS)`) | `MTKU0001` | `vendor/MT6789_Windows_Drivers/MT6789_UFSHCI_Storage` | **Verified** |
| **GPU & Display** | ARM Mali-G57 MC2 (Full Native Direct3D 9/10/11, OpenGL/GLES 3.2, OpenCL 3.0, Vulkan 1.3; Direct3D 12 in progress) + DISP OVL0/DSI0 + FHCTL | `SANI0062` / `SANI0004` | `vendor/mt6789-mali-winarm64/gpu` | **Verified (D3D12 in progress)** |
| **Hardware Video Codec** | MT6789 `VDEC` + `VENC` (KMDF + H.264 Media Foundation MFT) | `SANI0010` | `vendor/MT6789_Windows_Drivers/MT6789_Vcodec` | **Verified** |
| **Backlight & Buttons** | MT6789 DISP PWM & Power/Volume Buttons (S0ix backlight sleep/wake) | `SANI000B` | `vendor/MT6789_Windows_Drivers/MT6789_DISP_PWM_Buttons` | **Verified** |
| **Touchscreen & Pen** | FocalTech FT8205 SPI (volatile SRAM FW via `TouchBootDxe`) | `SANI0001` | `Drivers/FocalTech_FT8205_Touch` + `AcpiDxe/FocalTech_FT8205_Touch/TouchBootDxe` | **Verified** |
| **Pogo Dock** | MID UART Magnetic Keyboard & Trackpad | `SANI000F` / `ROOT\MIDUARTPOGO` | `Drivers/MID_UART_PogoDock` | **Verified** |
| **Battery & Charger** | MT6366 PMIC PWRAP + Southchip SC89890H | `SANI0005` | `Drivers/MT6366_SC89890H_Battery` | **Verified** |
| **Audio & Mic** | MT6366 Codec + AW87391 Quad Speakers + Dual Mic | `SANI0008` | `Drivers/MT6366_AW87391_Audio` | **Verified** |
| **Dual Camera** | ISP6s (`HI1333` Rear + `S5K4HAYX` Front, 30 fps) | `SANI000E` | `vendor/MT6789_Windows_Drivers/MT6789_ISP6s_CamSys` + `Drivers/HI1333_S5K4HAYX_CameraSensors` | **Verified** |
| **USB Host & Auto-OTG** | MUSB20 USB 2.0 Host + AW35615 Type-C DRP | `SANI000A` | `vendor/MT6789_Windows_Drivers/MT6789_MUSB20_Host` | **Verified** |
| **Wi-Fi** | MediaTek MT6631 ConnSys Wi-Fi Gen4m | `SANI0007` | `vendor/MT6789_Windows_Drivers/MT6631_WiFi` | **Verified** |
| **Bluetooth** | MediaTek MT6631 ConnSys Bluetooth 5.4 | `SANI0006` | `vendor/MT6789_Windows_Drivers/MT6631_Bluetooth` | **Verified** |
| **Cellular Modem** | MT6789 Gen97 Dual-SIM DSSA 4G LTE (MbbCx) | `SANI0009` | `vendor/MT6789_Windows_Drivers/MT6789_Gen97_Modem` | **Verified** |
| **Hardware TPM 2.0** | TrustKernel S-EL1 CRB fTPM 2.0 | `MSFT0101` | `vendor/MT6789_ACPI/MT6789_TrustKernel_fTPM` + Inbox `tpm.inf` | **Verified** |
| **Thermal & CPUFreq** | MT6789 LVTS Thermal + big.LITTLE DVFS Governor | `SANI0063` / `SANI000D` | `vendor/MT6789_Windows_Drivers/MT6789_LVTS_Thermal` & `MT6789_CPUFreq` | **Verified** |

See **[Acpi/ACPI_TREE.md](Acpi/ACPI_TREE.md)** for the full `\_SB` diagram, disjoint MMIO/IRQ contract, and LIFO `ReadyToBoot` rules.

---

## Quickstart (Build `boot.img` & Deploy Windows 11 ARM64)

1. Clone the unified **[SAN_UEFI](https://github.com/ahsanihlwn/SAN_UEFI)** firmware core (automatically pulls pinned `Common/edk2`; `Silicon/MediaTek` and `SanCorePkg` are included) and clone this Device Tree right inside `SAN_UEFI/device/itel/p13001l`:
   ```bash
   git clone --recurse-submodules --shallow-submodules https://github.com/ahsanihlwn/SAN_UEFI.git
   git clone --recurse-submodules https://github.com/ahsanihlwn/SAN_Device_Itel_P13001L.git SAN_UEFI/device/itel/p13001l
   ```
   *(Already cloned without `--recurse-submodules`? Run `git submodule update --init --recursive` inside the folder.)*
2. Extract the 3 proprietary runtime firmware blobs from your own device's stock `/vendor/firmware/` into `SAN_UEFI/LocalFirmware/` (`PrivateTouchPayload.bin`, `PrivateConnSys1d1.bin`, `WIFI_RAM_CODE_soc2_2_1d_1.bin` — see exact extraction & packing commands in [Compiling `SAN_UEFI` → Preparing `LocalFirmware/`](https://ahsanihlwn.github.io/SAN_UEFI_Utility/05-building-and-testing/compiling-san-uefi.html#preparing-san-uefi-localfirmware-proprietary-vendor-sram-blobs)).
3. Validate and build the flashable UEFI `boot-SAN-I-p13001l.img` (Linux / WSL2 for full EDK II FV + `boot.img`; Windows supports `build-ui`, `build-shim` & DSC/FDF codegen):
   ```bash
   python3 SAN_UEFI/san.py --device itel/p13001l validate
   python3 SAN_UEFI/san.py --device itel/p13001l build-uefi --revision 001
   ```
4. Compile + test-sign the Windows ARM64 drivers from `Drivers/`, `vendor/MT6789_Windows_Drivers/`, and `vendor/mt6789-mali-winarm64/` with WDK ARM64, then deploy Windows 11 ARM64 onto `userdata` with **[SAN_I_Tools](https://github.com/ahsanihlwn/SAN_I_Tools)** (`--san-uefi .\SAN_UEFI --device itel/p13001l --drivers-dir <your-compiled-drivers-folder>`).

---

## Legal & Safety Notice

This repository contains **pure source code only** — **zero proprietary vendor firmware binaries**, **zero prebuilt `.sys`/`.efi`/`.cat` binaries**, **zero private signing keys**, and **zero per-device calibration/IMEI data**. Always back up your stock `boot_a` / `lk_a` / `nvram` / `nvdata` partitions before flashing any UEFI firmware.

---

## Credits & Upstream Attribution

- **[linux-mediatek/edk2-mtk](https://github.com/linux-mediatek/edk2-mtk)** — SAN UEFI I's MediaTek ARM64 EDK II silicon foundation and initial port were originally built starting from `linux-mediatek/edk2-mtk`.
- **[TianoCore EDK II](https://github.com/tianocore/edk2)** — Upstream UEFI/PI reference implementation.
