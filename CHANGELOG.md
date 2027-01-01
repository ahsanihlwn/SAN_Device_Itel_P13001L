# Changelog

All notable changes to **SAN_Device_Itel_P13001L** (itel VistaTab 30 Pro board ACPI, UEFI device tree, and board-specific Windows 11 ARM64 drivers) are documented in this file.

## [2027-01-01] - Complete Recursive-Clone Layout via Git Submodules & Clean Manifests

- **Single-Source Submodule Wiring (`.gitmodules`, `vendor/`):**
  - Linked `MT6789_ACPI`, `MT6789_Windows_Drivers`, and `mt6789-mali-winarm64` under `vendor/` as Git submodules so `git clone --recurse-submodules` produces a complete, self-contained ACPI DXE + Windows/WinPE driver source tree with zero duplicated files.
- **Completed Missing Board ACPI DXE Source & EDK II Boot Package (`AcpiDxe/`, `P13001LPkg/`):**
  - Added `P13001LPkg/` pure-source EDK II platform package (`BootShim`, `PrePi`, `LkHandoffDxe` GOP, `GicHandoffDxe`, `BootProgressDxe`, `CpuDxe`, `AutoBoot` + 6-stage UFS `UfsWake`..`UserdataView`, `Fastboot`, `RamLoad`, `InstallerRam`, `PlatformCheck`, `BootCheck`) and restored all 32 boot modules in `efi_modules.sancfg`.
  - Fixed all 5 board `AcpiDxe/` `.inf` manifests (`TouchBootDxe`, `TouchAcpiDxe`, `PogoKeyboardDxe`, `AudioAcpiDxe`, `BatteryAcpiDxe`) to remove broken `../../` paths (`22/22` C files verified with ARM64 `clang -fsyntax-only`), paired with `vendor/MT6789_ACPI` (`Mt6789Pkg.dec` + `41/41` ARM64 `clang` clean).
- **Eliminated Local `FINAL_DRIVER` & Missing-Tool References (`efi_modules.sancfg`, `winpe_drivers.sancfg`):**
  - Replaced all local PC `@FINAL_DRIVER/...` and `final_driver_rel` paths with real paths inside the cloned repository (`vendor/...`, `AcpiDxe/...`, `Drivers/...`).
  - Removed 8 optional CLI tool entries from `winpe_drivers.sancfg` that had no published source code; every remaining driver and companion entry maps directly to source code present in the clone.

## [2026-12-30] - Native Windows 11 Tablet Hardware Identity (`SAN_UEFI rev 059`)

- **SMBIOS Type 2 & Type 3 Tablet Enclosure (`board.sancfg`, `efi_modules.sancfg`, `SanSmbiosDxe`):**
  - Updated `SanSmbiosIdentityDxe` (`SAN_UEFI rev 059`) to publish DMTF SMBIOS **Type 3 (`MiscChassisTablet = 0x1E / 30`)** and **Type 2 (`BaseBoardTypeMotherBoard = 0x0A`, linked to Type 3 `ChassisHandle`)** alongside ACPI `FADT.Preferred_PM_Profile = 8` (Slate/Tablet).
  - Updated `board.sancfg` (`chassis_type = 30`, `release_date = "12/30/2026"`) and `efi_modules.sancfg` metadata.
  - Live-verified on physical `itel VistaTab 30 Pro` (`P13001L`) with Windows 11 ARM64 Build 26100, paired with `MT6789_DISP_PWM_Buttons 0.1.0.14` (display-off backlight fix) and `SAN_I_Tools` Tablet posture (`ConvertibleSlateMode = 0`, `ConvertibilityEnabled = 1`).

## [2026-12-30] - Warm-Reboot Shutdown Deadlock Fix (`MT6366_AW87391_Audio` `0.1.0.13`)

- **`Drivers/MT6366_AW87391_Audio` (`MtkAudioAdapter.cpp`, `Mtk6366Aw87391Audio.inf`, `0.1.0.13`):**
  - Replaced unbounded `IoBuildDeviceIoControlRequest` + `KeWaitForSingleObject(..., NULL)` in `PmicIoctlLocked` (`IOCTL_MTK_BAT_AUDIO_PWRAP_RW`) with cancel-safe `IoAllocateIrp` + `ExAllocatePool2` + completion routine (`750 ms` bounded timeout + `IoCancelIrp`).
  - Eliminated the `PowerSystemShutdown` deadlock when `ACPI\SANI0005` (`Mtk6366Sc89890hBat`) enters `D3Final` before audio `PowerChangeState(D3)`, cutting warm-reboot time from `327.7 s` down to **`20.4–22.2 s`** (2/2 live silicon cycles, `0` Event 41/6008).

## [2026-12-30] - MT6789 Hardware Video Codec (`ACPI\SANI0010` / `Vcodec.asl`)

- Added disjoint **`Acpi/Vcodec.asl`** (`\_SB.VCD0`, `ACPI\SANI0010`, VDEC `0x16000000` GSIV `490` + VENC `0x17000000..0x17021FFF` GSIV `374`), updated `Acpi/ACPI_TREE.md` and `Acpi/build_acpi.sh` (18 verified ACPI tables).
- Registered **`VcodecAcpiDxe`** (`9F5B8C3D-1301-4C8A-A4E2-74D108B4A010`) in `efi_modules.sancfg` and **`MT6789_Vcodec`** (`MtkVcodec.inf` `0.1.0.6` + `MtkVcodecMft.dll` + `mtkvcodecstat.exe`) in `winpe_drivers.sancfg`.
- Live-verified on physical `P13001L` (`SAN_UEFI rev 058`): 100.0000% bit-exact H.264 720p/1080p decode, 1080p I+P+B `.mp4` `64–82 FPS` (`12.1×–18.8×` lower CPU), 720p VENC→VDEC 5/5 loopback, and 728-frame stress + Display OFF/ON recovery.

## [2026-12-28] - Modern Standby (S0ix) Board Driver Updates

Live-verified on physical `itel VistaTab 30 Pro` (`P13001L`) hardware running Windows 11 ARM64 (Build 26100) across `>5 min` Modern Standby (`S0ix`) sleep/wake cycles and physical power-button wake.

### Updated Board Drivers
- **`Drivers/MT6366_AW87391_Audio` (`0.1.0.12`):**
  - Configured PortCls idle power management (`ConservationIdleTime=10s`, `PerformanceIdleTime=20s`, `IdlePowerState=D3`).
  - Gates `APLL2` OFF (`EN=0`) when audio transitions to idle `D3` while keeping the `AW35615` I2C6 proxy active in `D3` and verifying clean `D3 -> D0 -> D3` WAV playback recovery.
- **`Drivers/FocalTech_FT8205_Touch` (`0.0.0.13`):**
  - Modern Standby S0ix `D0Entry`/`D0Exit` power management and clean touch/pen wake recovery after sleep.
- **`Drivers/MID_UART_PogoDock` (`0.0.0.118`):**
  - Modern Standby S0ix `D0Entry`/`D0Exit` UART/HID dock suspend & resume hardening.

## [2026-12-24] - Audio AW35615 D3 Proxy & PogoDock Bring-Up
- `MT6366_AW87391_Audio` `0.1.0.9`: AW35615 I2C6 proxy support while PortCls audio is idle in D3; stock ACC mic mode (`mic-type=1`) + `+30 dB` capture gain map.
- `MID_UART_PogoDock` `0.0.0.115`: PogoDock ACPI `SANI000F` and full driver/tool manifest.
