# Device ACPI Tree — itel VistaTab 30 Pro (`itel/p13001l` / MT6789)

This directory defines the complete, **100% MMIO-disjoint** ACPI namespace (`\_SB`) verified live on Windows 11 ARM64 (Build 26100) via `pnputil /enum-devices /bus ACPI` under **RennsProject SAN I UEFI**.

## ACPI Namespace Hierarchy (`\_SB`)

```mermaid
flowchart TD
    ROOT["\_SB (System Bus — DSDT + MADT + PPTT + GTDT + FADT)"]
    ROOT --> CPUS["CP00..CP07 (ACPI0007)<br/>6x Cortex-A55 + 2x Cortex-A76 (PSCI EL2)"]
    ROOT --> UFS["UFS0 (MTKU0001)<br/>UFSHCI 0x11270000, GSIV 169"]
    ROOT --> GPU["GPU0 (SANI0062 / SANI0004)<br/>ARM Mali-G57 MC2 + OVL0/DSI0/M4U/GCE"]
    ROOT --> DPW["DPW0 (SANI000B)<br/>DISP PWM Backlight & Physical Buttons"]
    ROOT --> TCH["TCH0 (SANI0001)<br/>FocalTech FT8205 SPI0 Touch & Pen"]
    ROOT --> POGO["POGO (SANI000F)<br/>MID UART2 Magnetic Pogo Keyboard & Trackpad"]
    ROOT --> BAT["BAT0 (SANI0005)<br/>MT6366 PMIC PWRAP + SC89890H Charger"]
    ROOT --> AUD["AUD0 (SANI0008)<br/>MT6366 + AW87391 Quad Speakers & Mic"]
    ROOT --> CAM["CAM0 (SANI000E)<br/>ISP6s Dual Camera (HI1333 + S5K4HAYX)"]
    ROOT --> USB["USB0 (SANI000A)<br/>MUSB20 USB 2.0 Host / Auto-OTG"]
    ROOT --> WCN["WCN0 (SANI0006)<br/>MT6631 ConnSys Bluetooth 5.4 + GPIO Proxy"]
    ROOT --> WIF["WIF0 (SANI0007)<br/>MT6631 ConnSys Wi-Fi Gen4m"]
    ROOT --> MDM["MDM0 (SANI0009)<br/>MT6789 Gen97 Dual-SIM 4G LTE Modem"]
    ROOT --> TPM["TPM0 (MSFT0101)<br/>TrustKernel S-EL1 Hardware fTPM 2.0"]
    ROOT --> CPUF["CPUP (SANI000D)<br/>big.LITTLE CPU Frequency Governor"]
    ROOT --> GTH["GTH0 (SANI0063)<br/>LVTS Thermal Sensor"]
    ROOT --> VCD["VCD0 (SANI0010)<br/>MT6789 Hardware Video Codec (VDEC + VENC)"]
```

## Complete Disjoint Hardware & ACPI Contract

Every ASL file in this directory compiles cleanly with ACPICA `iasl` (zero errors) and owns strictly non-overlapping MMIO windows so Windows never raises `CM_PROB_CONFLICT` (`Code 12`):

| ASL Source | Device | `_HID` | Subsystem | Primary MMIO / Resources | GIC SPI -> GSIV (`+32`) | Live Windows Status |
|---|---|---|---|---|---|---|
| [`DSDT.asl`](DSDT.asl) | `CP00..CP07` | `ACPI0007` | 8× ARM64 CPUs (`6×A55 + 2×A76`, S0ix FADT `0x00300000`, PM Profile `8` Slate) | `MADT` + `PPTT` + `GTDT` (`13 MHz`) | PPIs `27/29/30` | **8/8 Started** |
| [`MtkUfshci.asl`](MtkUfshci.asl) | `UFS0` | `MTKU0001` | MT6789 UFSHCI Storage Controller | `0x11270000` (`0x2300`) | `169` | **Started** |
| [`MaliGpu.asl`](MaliGpu.asl) + [`MaliGpuDisplay.asl`](MaliGpuDisplay.asl) | `GPU0` | `SANI0004` / `SANI0062` | ARM Mali-G57 MC2 + DISP OVL0/DSI0 + FHCTL | `0x13000000`, `0x14000000..0x14013000` | Mali Job/MMU/GPU IRQs | **Started** |
| [`DisplayPower.asl`](DisplayPower.asl) | `DPW0` | `SANI000B` | Display Backlight PWM & Physical Buttons | `0x1100E000` / PWM & GPIO | Polled/VHF | **Started** |
| [`FocalTechTouch.asl`](FocalTechTouch.asl) | `TCH0` | `SANI0001` | FocalTech FT8205 SPI Touch & Pen | SPI0 `0x1100A000` (volatile SRAM FW via UEFI) | Polled/VHF | **Started** |
| [`PogoDock.asl`](PogoDock.asl) | `POGO` | `SANI000F` | MID UART Magnetic Pogo Keyboard & Trackpad Dock | UART2 `0x11004000` (`0x1000`) | Polled/VHF | **Started** |
| [`Battery.asl`](Battery.asl) | `BAT0` | `SANI0005` | MT6366 PMIC PWRAP + SC89890H Charger | PWRAP `0x10026000`, I2C5 `0x11017000` | Polled | **Started** |
| [`Audio.asl`](Audio.asl) | `AUD0` | `SANI0008` | MT6366 Audio + AW87391 Amps + I2C6 Proxy | AFE `0x11210000`, SRAM `0x11212000`, I2C6 | `266` | **Started** |
| [`CamSys.asl`](CamSys.asl) | `CAM0` | `SANI000E` | ISP6s Dual Camera (`HI1333` Rear + `S5K4HAYX` Front) | CAMSV / SENINF / CSI / I2C2 & I2C4 | `383`, `391`, `392` | **Started** |
| [`UsbHost.asl`](UsbHost.asl) | `USB0` | `SANI000A` | MUSB20 USB 2.0 Host / Auto-OTG | MUSB `0x11200000`, PHY `0x11F40000` | `160` | **Started** |
| [`ConnSysBt.asl`](ConnSysBt.asl) | `WCN0` | `SANI0006` | MT6631 ConnSys Bluetooth 5.4 + GPIO Proxy | BTIF `0x1100C000`, ConnSys `0x18000000+` | `222`, `440` | **Started** |
| [`ConnSysWifi.asl`](ConnSysWifi.asl) | `WIF0` | `SANI0007` | MT6631 ConnSys Wi-Fi Gen4m | ConnSys HIF/WF `0x18000000+` | `441` | **Started** |
| [`Modem.asl`](Modem.asl) | `MDM0` | `SANI0009` | MT6789 Gen97 Dual-SIM 4G LTE Modem | CCIF / DPMAIF / MD1 EMI | `142`, `258`, `259`, `273` | **Started** |
| [`Ftpm.asl`](Ftpm.asl) | `TPM0` | `MSFT0101` | TrustKernel S-EL1 Hardware fTPM 2.0 (CRB) | CRB `0x705FE000` + `TPM2` Rev 4 | SMC CRB | **Started** |
| [`CpuFreq.asl`](CpuFreq.asl) | `CPUP` | `SANI000D` | MT6789 big.LITTLE CPU Frequency Scaling | MCUCFG / APMIXED / FHCTL PLLs | — | **Started** |
| [`GpuThermalSensor.asl`](GpuThermalSensor.asl) | `GTH0` | `SANI0063` | MT6789 LVTS Thermal Sensor | LVTS `0x1100B000` | — | **Started** |
| [`Vcodec.asl`](Vcodec.asl) | `VCD0` | `SANI0010` | MT6789 Hardware Video Codec (`VDEC` + `VENC`) | `0x16000000`, `0x17000000`, `0x17010000`, `0x17020000` | `490`, `374` | **Started** |

## Critical UEFI Dispatch & Runtime Ordering Rules

1. **LIFO `ReadyToBoot` Rule (`ConnSysWifiDxe` BEFORE `ConnSysBtDxe`):**
   EDK II invokes `EVT_SIGNAL_READY_TO_BOOT` callbacks in **LIFO** order. `ConnSysWifiDxe` MUST appear earlier in `efi_modules.sancfg` (`load_before = ["ConnSysBtDxe"]`) so that `ConnSysBtDxe` executes first at `ReadyToBoot` (powering on MT6631 ConnSys and loading the `1d_1` EMI ROM patches) before `ConnSysWifiDxe` installs `\_SB.WIF0`.
2. **Volatile Firmware Payloads (`freeform_raw`):**
   - `FocalTechFt8205TouchBootDxe` requires user-extracted volatile touch firmware at FFS GUID `BDC5AF80-86A6-4A48-B40E-F713B1301A01`.
   - `MtkConnSysBtDxe` requires user-extracted `1d_1` ConnSys ROM patch bundle at FFS GUID `9F5B8C3D-1301-4C8A-A4E2-74D108B4A1D1`.
   - **Never commit vendor firmware blobs to public git repositories.** Extract them locally from your own device's stock firmware dump.
3. **Modern Standby (`S0ix`) `FADT` (`0x00300000`) & Storage Safety:**
   `FADT` enables `HW_REDUCED_ACPI | LOW_POWER_S0_IDLE_CAPABLE` (`0x00300000`) with `Preferred_PM_Profile = 8` (Slate/Tablet), paired with `StorageD3InModernStandby = 0` (applied automatically by `SAN_I_Tools`) so UFS storage remains boot-safe across Modern Standby sleep/wake cycles while avoiding `0x0000007B`.
4. **Shared Bus Proxies (Zero Overlapping MMIO):**
   - `AUD0` (`I2C6`) exposes a kernel-mode allowlisted proxy for Type-C `AW35615` DRP (`USB0`).
   - `WCN0` (`GPIO`) exposes a kernel-mode allowlisted proxy for camera `RST`/`PDN`/`MCLK` (`CAM0`) and `GPIO 86` `DRVBUS` (`USB0`).
   - `BAT0` (`PWRAP` + `I2C5`) stays strictly disjoint from all other devices.
