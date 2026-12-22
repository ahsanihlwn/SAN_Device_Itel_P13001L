/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Windows ARM64 Battery Miniclass (battc.sys) & SC89890H Charger Driver
 * for MediaTek MT6789.
 *
 * Hardware contract (stock vendor_boot/dtb/0.dts & dtbo.img):
 *   - ACPI _HID: SANI0005
 *   - MMIO 0: 0x10026000 len 0x1000 (MT6789 PWRAP SWINF2 -> MT6366 PMIC)
 *   - MMIO 1: 0x11017000 len 0x1000 (MT6983-compat I2C5 -> SC89890H @ 0x6A)
 *
 * Safety invariants:
 *   - Verifies MT6789 ACPI FACP before mapping/touching MMIO (unless MTK_BAT_VM_TEST).
 *   - Accepts only the exact two stock-derived MMIO ranges from PnP Translated list.
 *   - Serializes all PWRAP, I2C5, estimator, and battc state with WdfWaitLock.
 *   - Never resets I2C5 bus (preserves shared RT5133 regulators).
 *   - Never touches USB2 PHY (0x11f40000) or MUSB (0x11200000).
 *   - Persists CRC32-verified SOC state in Windows Registry so SOC does not
 *     reset to stale PMIC RTC values across reboots.
 */
#include <ntifs.h>
#include <initguid.h>
#include <aux_klib.h>
/* Keep KMDF const context metadata out of clang writable .data section (avoids LNK4078). */
#define WDF_TYPE_DEFAULT_SECTION_NAME ".mtkwdf"
#include <wdf.h>
#include <wdmsec.h>
#include <batclass.h>
#include <wmistr.h>
#include <wmilib.h>

#include "MtkBatteryProfileData.h"
#include "MtkBatteryEstimator.h"
#include "MtkChargerPolicy.h"
#include "MtkTypecPd.h"
#include "MtkBatteryHwIo.h"
#include "MtkBatteryIoctl.h"
#include "RennsprojectMt6789GpuRails.h"

#define MT6366_PWRAP_PHYS_BASE  0x10026000ULL
#define SC89890H_I2C5_PHYS_BASE   0x11017000ULL
#define AW35615_I2C6_PHYS_BASE   0x1101A000ULL
#define MTK_BAT_MMIO_LENGTH      0x1000U
#define MTK_BAT_POLL_INTERVAL_MS 2000U
#define MTK_BAT_PERSIST_TICKS    15U /* Save state every ~30 seconds */

#define MTK_BAT_TAG_VALUE    1U
#define MTK_BAT_WIN_TO_UNIX_EPOCH_100NS 116444736000000000ULL

typedef struct _MTK_BAT_CONTEXT {
  WDFDEVICE              Device;
  WDFTIMER               PollTimer;
  WDFWORKITEM            PollWork;
  volatile LONG          PollQueued;
  volatile LONG          PollTicks;
  volatile LONG          PollRuns;
  volatile LONG          PollUpdates;
  volatile LONG          PollNotifyBegin;
  volatile LONG          PollNotifyEnd;
  WDFWAITLOCK            Lock;
  PVOID                  ClassData;
  WMILIB_CONTEXT         WmiLibContext;
  UNICODE_STRING         RegistryPathStr;
  BOOLEAN                WmiRegistered;
  BOOLEAN                Running;
  BOOLEAN                PersistLoaded;
  BOOLEAN                PersistSaved;
#ifndef MTK_BAT_VM_TEST
  HANDLE                 GpuRailHandle;
  PVOID                  GpuRailRegistration;
#endif

  PUCHAR                 PwrapVa;
  PUCHAR                 I2c5Va;
  PUCHAR                 I2c6Va;
  MT6366_PWRAP_DEV          PwrapDev;
  SC89890H_I2C5_DEV           I2c5Dev;
  SC89890H_I2C5_DEV           I2c6Dev;

  ULONG                  BatteryTag;
  BOOLEAN                NotifyEnabled;
  BATTERY_NOTIFY         Notify;
  ULONG                  LastNotifiedPowerState;
  ULONG                  LastNotifiedPercent;

  MTK_BAT_ESTIMATOR      Estimator;
  MTK_BAT_WINDOWS_STATUS WinStatus;
  MT6366_PMIC_BAT_READOUT   LastPmic;
  SC89890H_DECODED    LastCharger;
  MTK_BAT_CHARGER_CTRL_STATE ChargerCtrl;
  MTK_BAT_CHARGER_TARGET     LastTarget;
  AW35615_TYPEC_PD_STATE     TypecPd;
  MTK_BAT_CHARGER_POLICY_MODE PolicyMode;
  ULONG                  ProfileId;
  ULONG                  TicksSinceSave;
  BOOLEAN                OtgLeaseActive;
  uint32_t               PmicKeyReadSeq;
#ifdef MTK_BAT_VM_TEST
  LONG                   VmSimCar;
  ULONG                  VmSimTicks;
#endif
} MTK_BAT_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MTK_BAT_CONTEXT, Mtk6366BatContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD Mtk6366BatDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE Mtk6366BatPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE Mtk6366BatReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY Mtk6366BatD0Entry;
EVT_WDF_DEVICE_D0_EXIT Mtk6366BatD0Exit;
EVT_WDF_TIMER Mtk6366BatPollTimer;
EVT_WDF_WORKITEM Mtk6366BatPollWorker;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Mtk6366BatIoDeviceControl;
EVT_WDFDEVICE_WDM_IRP_PREPROCESS Mtk6366BatWdmDeviceControl;
EVT_WDFDEVICE_WDM_IRP_PREPROCESS Mtk6366BatWdmSystemControl;

/* Force a relocation entry for ARM64 PE image integrity */
static PVOID volatile gMtk6366BatRelocAnchor = (PVOID)DriverEntry;

/* ==================== Board & Time Helpers ==================== */

static BOOLEAN VerifyMT6789Board(VOID) {
#ifdef MTK_BAT_VM_TEST
  return TRUE;
#else
  UCHAR buf[512];
  UCHAR sum = 0;
  ULONG len = 0, i;
  if (!NT_SUCCESS(AuxKlibInitialize())) return FALSE;
  if (!NT_SUCCESS(AuxKlibGetSystemFirmwareTable(0x41435049U, 0x50434146U, buf, sizeof(buf), &len))) {
    return FALSE;
  }
  if (len < 36U || len > sizeof(buf)) return FALSE;
  if (RtlCompareMemory(buf, "FACP", 4) != 4) return FALSE;
  if (RtlCompareMemory(buf + 10, "EDK2  ", 6) != 6) return FALSE;
  if (RtlCompareMemory(buf + 16, "BOCHS ", 6) == 6 ||
      RtlCompareMemory(buf + 16, "BXPC  ", 6) == 6) return FALSE;
  for (i = 0; i < len; ++i) sum = (UCHAR)(sum + buf[i]);
  return sum == 0U;
#endif
}

static uint64_t GetMonotonicMs(VOID) {
  LARGE_INTEGER ticks;
  ULONG inc = KeQueryTimeIncrement();
  KeQueryTickCount(&ticks);
  return ((uint64_t)ticks.QuadPart * (uint64_t)inc) / 10000ULL;
}

static uint64_t GetWallUnixSec(VOID) {
  LARGE_INTEGER sysTime;
  KeQuerySystemTimePrecise(&sysTime);
  if ((uint64_t)sysTime.QuadPart <= MTK_BAT_WIN_TO_UNIX_EPOCH_100NS) return 0ULL;
  return ((uint64_t)sysTime.QuadPart - MTK_BAT_WIN_TO_UNIX_EPOCH_100NS) / 10000000ULL;
}

/* ==================== MMIO & Charger I/O Adapters ==================== */

static uint32_t MmioRead32(void *ctx, uint32_t off) {
  PUCHAR base = (PUCHAR)ctx;
  if (!base || off + sizeof(ULONG) > MTK_BAT_MMIO_LENGTH) return 0xFFFFFFFFU;
  return READ_REGISTER_ULONG((volatile ULONG *)(base + off));
}

static void MmioWrite32(void *ctx, uint32_t off, uint32_t val) {
  PUCHAR base = (PUCHAR)ctx;
  if (!base || off + sizeof(ULONG) > MTK_BAT_MMIO_LENGTH) return;
  WRITE_REGISTER_ULONG((volatile ULONG *)(base + off), val);
}

static uint16_t MmioRead16(void *ctx, uint32_t off) {
  PUCHAR base = (PUCHAR)ctx;
  if (!base || off + sizeof(USHORT) > MTK_BAT_MMIO_LENGTH) return 0xFFFFU;
  return READ_REGISTER_USHORT((volatile USHORT *)(base + off));
}

static void MmioWrite16(void *ctx, uint32_t off, uint16_t val) {
  PUCHAR base = (PUCHAR)ctx;
  if (!base || off + sizeof(USHORT) > MTK_BAT_MMIO_LENGTH) return;
  WRITE_REGISTER_USHORT((volatile USHORT *)(base + off), val);
}

static uint8_t MmioRead8(void *ctx, uint32_t off) {
  PUCHAR base = (PUCHAR)ctx;
  if (!base || off >= MTK_BAT_MMIO_LENGTH) return 0xFFU;
  return READ_REGISTER_UCHAR((volatile UCHAR *)(base + off));
}

static void MmioWrite8(void *ctx, uint32_t off, uint8_t val) {
  PUCHAR base = (PUCHAR)ctx;
  if (!base || off >= MTK_BAT_MMIO_LENGTH) return;
  WRITE_REGISTER_UCHAR((volatile UCHAR *)(base + off), val);
}

static void KernelStallUs(void *ctx, uint32_t us) {
  UNREFERENCED_PARAMETER(ctx);
  if (us == 0U) return;
  if (us >= 1000U && KeGetCurrentIrql() == PASSIVE_LEVEL) {
    LARGE_INTEGER interval;
    interval.QuadPart = -((LONGLONG)us * 10LL);
    KeDelayExecutionThread(KernelMode, FALSE, &interval);
  } else {
    KeStallExecutionProcessor(us);
  }
}

static int Sc8989xReadAdapter(void *ctx, uint8_t reg, uint8_t *out) {
  return Sc89890hI2c5Sc8989xReadByte((SC89890H_I2C5_DEV *)ctx, reg, out);
}

static int Sc8989xWriteAdapter(void *ctx, uint8_t reg, uint8_t val) {
  return Sc89890hI2c5Sc8989xWriteByte((SC89890H_I2C5_DEV *)ctx, reg, val);
}

/* ==================== Registry State Persistence ==================== */

static BOOLEAN LoadPersistedState(WDFDEVICE Device, MTK_BAT_PERSIST_STATE *out) {
  WDFKEY key = NULL;
  NTSTATUS st;
  UNICODE_STRING valName;
  ULONG len = 0, type = 0;
  MTK_BAT_PERSIST_STATE tmp;

  RtlZeroMemory(&tmp, sizeof(tmp));
  st = WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DRIVER, KEY_READ,
                                WDF_NO_OBJECT_ATTRIBUTES, &key);
  if (!NT_SUCCESS(st)) return FALSE;

  RtlInitUnicodeString(&valName, L"Mtk6366BatState");
  st = WdfRegistryQueryValue(key, &valName, sizeof(tmp), &tmp, &len, &type);
  WdfRegistryClose(key);

  if (!NT_SUCCESS(st) || type != REG_BINARY || len != sizeof(tmp)) return FALSE;
  if (!Mtk6366BatPersistValidate(&tmp)) return FALSE;
  *out = tmp;
  return TRUE;
}

static BOOLEAN SavePersistedState(MTK_BAT_CONTEXT *c) {
  WDFKEY key = NULL;
  NTSTATUS st;
  UNICODE_STRING valName;
  MTK_BAT_PERSIST_STATE blob;

  if (!c || !c->Estimator.initialized) return FALSE;
  RtlZeroMemory(&blob, sizeof(blob));
  Mtk6366BatPersistBuild(&c->Estimator, GetWallUnixSec(), (uint32_t)c->PolicyMode, &blob);

  st = WdfDeviceOpenRegistryKey(c->Device, PLUGPLAY_REGKEY_DRIVER, KEY_WRITE,
                                WDF_NO_OBJECT_ATTRIBUTES, &key);
  if (!NT_SUCCESS(st)) return FALSE;

  RtlInitUnicodeString(&valName, L"Mtk6366BatState");
  st = WdfRegistryAssignValue(key, &valName, REG_BINARY, sizeof(blob), &blob);
  WdfRegistryClose(key);
  if (NT_SUCCESS(st)) {
    c->PersistSaved = TRUE;
    return TRUE;
  }
  return FALSE;
}

/* ==================== Hardware Sampling & Control Cycle ==================== */

#ifndef MTK_BAT_VM_TEST
static int Aw35615ReadAdapter(void *ctx, uint8_t reg, uint8_t *buf, uint32_t len) {
  return Sc89890hI2c5Aw35615ReadBytes((SC89890H_I2C5_DEV *)ctx, reg, buf, len);
}

static int Aw35615WriteAdapter(void *ctx, uint8_t reg, const uint8_t *buf, uint32_t len) {
  return Sc89890hI2c5Aw35615WriteBytes((SC89890H_I2C5_DEV *)ctx, reg, buf, len);
}

static void Aw35615DelayAdapter(void *ctx, uint32_t us) {
  UNREFERENCED_PARAMETER(ctx);
  if (us >= 500U && KeGetCurrentIrql() == PASSIVE_LEVEL) {
    LARGE_INTEGER dt;
    dt.QuadPart = -((LONGLONG)us * 10LL);
    KeDelayExecutionThread(KernelMode, FALSE, &dt);
  } else if (us > 0U) {
    KeStallExecutionProcessor(us);
  }
}
#endif

static BOOLEAN SampleHardwareLocked(MTK_BAT_CONTEXT *c, MTK_BAT_HW_SAMPLE *sample) {
  RtlZeroMemory(sample, sizeof(*sample));
  sample->rtc_soc_pct = 0xFFU;
  sample->con0_soc_pct = 0xFFU;
  sample->monotonic_ms = GetMonotonicMs();
  sample->wall_unix_sec = GetWallUnixSec();

#ifdef MTK_BAT_VM_TEST
  /* Deterministic synthetic VM fixture — NEVER built into production binary. */
  c->VmSimTicks++;
  c->VmSimCar -= 10;
  c->LastPmic.vbat_mv = 4020U;
  c->LastPmic.vbat_raw = 24390U;
  c->LastPmic.bat_temp_mv = 750U;
  c->LastPmic.bat_temp_raw = 853U;
  c->LastPmic.ibat_ma_x10 = -6500;
  c->LastPmic.car_units = c->VmSimCar;
  c->LastPmic.rtc_soc_pct = 72U;
  c->LastPmic.con0_soc_pct = 72U;
  c->LastPmic.vbat_valid = 1U;
  c->LastPmic.temp_mv_valid = 1U;
  c->LastPmic.gauge_valid = 1U;
  c->LastPmic.rtc_valid = 1U;

  {
    static const uint8_t vm_regs[SC89890H_REG_COUNT] = {
      0x12, 0x01, 0x41, 0x1A, 0x21, 0x74, 0x8E, 0x85,
      0x03, 0x44, 0xC3, 0x00, 0x00, 0x94, 0x56, 0x55,
      0x00, 0x00, 0x00, 0x12, 0x64
    };
    Mtk6366Sc8989xDecodeSnapshot(vm_regs, &c->LastCharger);
  }
#else
  if (!c->PwrapDev.faulted) {
    Mt6366PmicSampleBattery(&c->PwrapDev, MTK_BAT_DTBO_R_FG_X10, MTK_BAT_DTBO_CAR_TUNE_X10, &c->LastPmic);
  }
  if (!c->I2c5Dev.faulted) {
    SC89890H_REG_IO scIo;
    scIo.ctx = &c->I2c5Dev;
    scIo.read_reg = Sc8989xReadAdapter;
    scIo.write_reg = Sc8989xWriteAdapter;
    if (Sc89890hChargerReadAll(&scIo, &c->LastCharger)) {
      int32_t tempDeciC = 250;
      uint8_t tempOk = 0U;
      if (c->LastPmic.temp_mv_valid &&
          Mtk6366BatNtcMvToDeciC(c->LastPmic.bat_temp_mv, MTK_BAT_DTBO_NTC_PULLUP_MV, &tempDeciC)) {
        tempOk = 1U;
      }

      /* Sense AW35615 Type-C CC Rp (1.5A/3.0A) & negotiate USB-PD Sink (5V/9V) on I2C6 (0x1101A000) */
      if (c->I2c6Va != NULL && !c->I2c6Dev.faulted && !c->LastCharger.otg_config) {
        AW35615_IO awIo;
        awIo.ctx = &c->I2c6Dev;
        awIo.read_bytes = Aw35615ReadAdapter;
        awIo.write_bytes = Aw35615WriteAdapter;
        awIo.delay_us = Aw35615DelayAdapter;

        if (!c->LastCharger.vbus_gd) {
          Aw35615TypecPdResetState(&c->TypecPd);
        } else {
          if (Aw35615TypecPdProbeAndSenseCc(&awIo, &c->TypecPd)) {
            if (!c->TypecPd.pd_attempted && c->TypecPd.active_cc != 0U &&
                c->PolicyMode == SC89890H_CHG_POLICY_AUTO) {
              if (Aw35615TypecPdTryNegotiateSink(&awIo, &c->TypecPd)) {
                /* Wait briefly for PD voltage transition (e.g. 5V -> 9V) then refresh SC89890H ADC */
                Aw35615DelayAdapter(NULL, 150000U);
                Sc89890hChargerReadAll(&scIo, &c->LastCharger);
              }
            }
          }
          if (c->TypecPd.pd_contract_ok && c->LastCharger.vbus_mv < 4000U) {
            c->TypecPd.pd_contract_ok = 0U;
          }
        }
      }

      c->ChargerCtrl.typec_rp_ma = c->TypecPd.rp_ma;
      c->ChargerCtrl.pd_contract_ok = c->TypecPd.pd_contract_ok;
      c->ChargerCtrl.pd_mv = c->TypecPd.pd_mv;
      c->ChargerCtrl.pd_ma = c->TypecPd.pd_ma;

      Sc89890hChargerComputeTarget(&c->ChargerCtrl, &c->LastCharger, tempOk, tempDeciC,
                              c->PolicyMode, &c->LastTarget);
      if (c->LastTarget.should_apply && !c->OtgLeaseActive && !c->LastCharger.otg_config) {
        if (Sc89890hChargerApplyTarget(&scIo, &c->ChargerCtrl, &c->LastCharger, &c->LastTarget)) {
          /* Refresh decoded snapshot after applying register changes */
          Sc89890hChargerReadAll(&scIo, &c->LastCharger);
        }
      }
    }
  }
#endif

  if (c->LastPmic.vbat_valid) {
    sample->vbat_mv = c->LastPmic.vbat_mv;
    sample->vbat_valid = 1U;
  } else if (c->LastCharger.valid && c->LastCharger.vbat_mv >= 2500U && c->LastCharger.vbat_mv <= 4600U) {
    /* Fallback to SC89890H BATV ADC if PMIC BATADC failed */
    sample->vbat_mv = c->LastCharger.vbat_mv;
    sample->vbat_valid = 1U;
  }

  if (c->LastPmic.gauge_valid) {
    sample->ibat_ma_x10 = c->LastPmic.ibat_ma_x10;
    sample->car_units = c->LastPmic.car_units;
    sample->gauge_valid = 1U;
  }
  if (c->LastPmic.temp_mv_valid &&
      Mtk6366BatNtcMvToDeciC(c->LastPmic.bat_temp_mv, MTK_BAT_DTBO_NTC_PULLUP_MV, &sample->temp_deci_c)) {
    sample->temp_valid = 1U;
  }
  if (c->LastPmic.rtc_valid) {
    sample->rtc_soc_pct = c->LastPmic.rtc_soc_pct;
    sample->con0_soc_pct = c->LastPmic.con0_soc_pct;
  }
  if (c->LastCharger.valid) {
    sample->vbus_present = (c->LastCharger.vbus_gd && c->LastCharger.pg_stat) ? 1U : 0U;
    sample->chrg_stat = c->LastCharger.chrg_stat;
  }

  return sample->vbat_valid ? TRUE : FALSE;
}

static BOOLEAN ShouldNotifyClassDriverLocked(MTK_BAT_CONTEXT *c) {
  if (!c->WinStatus.status_valid) return FALSE;
  if (c->WinStatus.power_state != c->LastNotifiedPowerState) return TRUE;
  if (c->WinStatus.soc_percent != c->LastNotifiedPercent) return TRUE;
  if (c->NotifyEnabled) {
    if (c->WinStatus.power_state != c->Notify.PowerState) return TRUE;
    if (c->WinStatus.remaining_mwh < c->Notify.LowCapacity) return TRUE;
    if (c->WinStatus.remaining_mwh > c->Notify.HighCapacity) return TRUE;
  }
  return FALSE;
}

/* ==================== battc.sys Miniport Callbacks ==================== */

static NTSTATUS Mtk6366BatQueryTag(PVOID Context, PULONG BatteryTag) {
  MTK_BAT_CONTEXT *c = (MTK_BAT_CONTEXT *)Context;
  NTSTATUS st = STATUS_NO_SUCH_DEVICE;
  if (!c || !BatteryTag) return STATUS_INVALID_PARAMETER;
  WdfWaitLockAcquire(c->Lock, NULL);
  if (c->Estimator.initialized && c->BatteryTag != BATTERY_TAG_INVALID) {
    *BatteryTag = c->BatteryTag;
    st = STATUS_SUCCESS;
  } else {
    *BatteryTag = BATTERY_TAG_INVALID;
  }
  WdfWaitLockRelease(c->Lock);
  return st;
}

static NTSTATUS CopyWideStringOut(LPCWSTR src, PVOID buf, ULONG bufLen, PULONG retLen) {
  SIZE_T chars = 0;
  ULONG bytes;
  while (src[chars] != L'\0') chars++;
  bytes = (ULONG)((chars + 1U) * sizeof(WCHAR));
  *retLen = bytes;
  if (bufLen < bytes) return STATUS_BUFFER_TOO_SMALL;
  RtlCopyMemory(buf, src, bytes);
  return STATUS_SUCCESS;
}

static NTSTATUS Mtk6366BatQueryInformation(PVOID Context, ULONG BatteryTag,
                                       BATTERY_QUERY_INFORMATION_LEVEL Level, LONG AtRate,
                                       PVOID Buffer, ULONG BufferLength, PULONG ReturnedLength) {
  MTK_BAT_CONTEXT *c = (MTK_BAT_CONTEXT *)Context;
  MTK_BAT_WINDOWS_STATUS ws;
  NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
  UNREFERENCED_PARAMETER(AtRate);

  if (!c || !ReturnedLength) return STATUS_INVALID_PARAMETER;
  *ReturnedLength = 0;

  WdfWaitLockAcquire(c->Lock, NULL);
  if (!c->Estimator.initialized || BatteryTag != c->BatteryTag) {
    WdfWaitLockRelease(c->Lock);
    return STATUS_NO_SUCH_DEVICE;
  }
  ws = c->WinStatus;
  WdfWaitLockRelease(c->Lock);

  switch (Level) {
    case BatteryInformation: {
      BATTERY_INFORMATION info;
      if (BufferLength < sizeof(info)) {
        *ReturnedLength = sizeof(info);
        return STATUS_BUFFER_TOO_SMALL;
      }
      RtlZeroMemory(&info, sizeof(info));
      info.Capabilities = BATTERY_SYSTEM_BATTERY;
      info.Technology = 1; /* Secondary rechargeable */
      info.Chemistry[0] = 'L'; info.Chemistry[1] = 'I';
      info.Chemistry[2] = 'O'; info.Chemistry[3] = 'N';
      info.DesignedCapacity = ws.designed_mwh;
      info.FullChargedCapacity = ws.full_charged_mwh;
      info.DefaultAlert1 = ws.full_charged_mwh / 20U; /* 5% critical */
      info.DefaultAlert2 = ws.full_charged_mwh / 10U; /* 10% low */
      info.CriticalBias = 0;
      info.CycleCount = 0;
      RtlCopyMemory(Buffer, &info, sizeof(info));
      *ReturnedLength = sizeof(info);
      st = STATUS_SUCCESS;
      break;
    }
    case BatteryGranularityInformation: {
      BATTERY_REPORTING_SCALE scales[2];
      scales[0].Granularity = 50U;
      scales[0].Capacity = ws.full_charged_mwh / 10U;
      scales[1].Granularity = 100U;
      scales[1].Capacity = ws.full_charged_mwh;
      *ReturnedLength = sizeof(scales);
      if (BufferLength < sizeof(scales)) return STATUS_BUFFER_TOO_SMALL;
      RtlCopyMemory(Buffer, scales, sizeof(scales));
      st = STATUS_SUCCESS;
      break;
    }
    case BatteryTemperature: {
      if (!ws.temp_valid) return STATUS_INVALID_DEVICE_REQUEST;
      *ReturnedLength = sizeof(ULONG);
      if (BufferLength < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
      *(PULONG)Buffer = ws.temp_deci_kelvin;
      st = STATUS_SUCCESS;
      break;
    }
    case BatteryEstimatedTime: {
      *ReturnedLength = sizeof(ULONG);
      if (BufferLength < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
      *(PULONG)Buffer = ws.estimated_sec;
      st = STATUS_SUCCESS;
      break;
    }
    case BatteryDeviceName:
      st = CopyWideStringOut(L"MT6789-BAT0", Buffer, BufferLength, ReturnedLength);
      break;
    case BatteryManufactureName:
      st = CopyWideStringOut(L"MediaTek MT6789 Platform (MT6366)", Buffer, BufferLength, ReturnedLength);
      break;
    case BatteryUniqueID:
      st = CopyWideStringOut(L"MT6789-MT6366-SC89890H", Buffer, BufferLength, ReturnedLength);
      break;
    case BatterySerialNumber:
      st = CopyWideStringOut(L"0001", Buffer, BufferLength, ReturnedLength);
      break;
    case BatteryManufactureDate:
    default:
      st = STATUS_INVALID_DEVICE_REQUEST;
      break;
  }
  return st;
}

static NTSTATUS Mtk6366BatQueryStatus(PVOID Context, ULONG BatteryTag, PBATTERY_STATUS BatteryStatus) {
  MTK_BAT_CONTEXT *c = (MTK_BAT_CONTEXT *)Context;
  if (!c || !BatteryStatus) return STATUS_INVALID_PARAMETER;
  WdfWaitLockAcquire(c->Lock, NULL);
  if (!c->Estimator.initialized || BatteryTag != c->BatteryTag || !c->WinStatus.status_valid) {
    WdfWaitLockRelease(c->Lock);
    return STATUS_NO_SUCH_DEVICE;
  }
  BatteryStatus->PowerState = c->WinStatus.power_state;
  BatteryStatus->Capacity = c->WinStatus.remaining_mwh;
  BatteryStatus->Voltage = c->WinStatus.voltage_mv;
  BatteryStatus->Rate = c->WinStatus.rate_mw;
  WdfWaitLockRelease(c->Lock);
  return STATUS_SUCCESS;
}

static NTSTATUS Mtk6366BatSetStatusNotify(PVOID Context, ULONG BatteryTag, PBATTERY_NOTIFY BatteryNotify) {
  MTK_BAT_CONTEXT *c = (MTK_BAT_CONTEXT *)Context;
  if (!c || !BatteryNotify) return STATUS_INVALID_PARAMETER;
  WdfWaitLockAcquire(c->Lock, NULL);
  if (BatteryTag != c->BatteryTag) {
    WdfWaitLockRelease(c->Lock);
    return STATUS_NO_SUCH_DEVICE;
  }
  c->Notify = *BatteryNotify;
  c->NotifyEnabled = TRUE;
  WdfWaitLockRelease(c->Lock);
  return STATUS_SUCCESS;
}

static NTSTATUS Mtk6366BatDisableStatusNotify(PVOID Context) {
  MTK_BAT_CONTEXT *c = (MTK_BAT_CONTEXT *)Context;
  if (!c) return STATUS_INVALID_PARAMETER;
  WdfWaitLockAcquire(c->Lock, NULL);
  c->NotifyEnabled = FALSE;
  WdfWaitLockRelease(c->Lock);
  return STATUS_SUCCESS;
}

static NTSTATUS Mtk6366BatSetInformation(PVOID Context, ULONG BatteryTag,
                                     BATTERY_SET_INFORMATION_LEVEL Level, PVOID Buffer) {
  MTK_BAT_CONTEXT *c = (MTK_BAT_CONTEXT *)Context;
  UNREFERENCED_PARAMETER(Buffer);
  if (!c) return STATUS_INVALID_PARAMETER;
  if (BatteryTag != c->BatteryTag) return STATUS_NO_SUCH_DEVICE;
  if (Level == BatteryCriticalBias) return STATUS_SUCCESS;
  return STATUS_NOT_SUPPORTED;
}

/* ==================== WMI Support (BatteryClassSystemControl) ==================== */

static const GUID gMtk6366BatClassGuid = {
  0x72631e54, 0x78a4, 0x11d0, { 0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a }
};

static NTSTATUS Mtk6366BatWmiQueryRegInfo(PDEVICE_OBJECT DeviceObject, PULONG RegFlags,
                                      PUNICODE_STRING InstanceName,
                                      PUNICODE_STRING *RegistryPath,
                                      PUNICODE_STRING MofResourceName,
                                      PDEVICE_OBJECT *Pdo) {
  WDFDEVICE dev = WdfWdmDeviceGetWdfDeviceHandle(DeviceObject);
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(dev);
  UNREFERENCED_PARAMETER(InstanceName);
  UNREFERENCED_PARAMETER(MofResourceName);
  *RegFlags = WMIREG_FLAG_INSTANCE_PDO;
  RtlInitUnicodeString(&c->RegistryPathStr, WdfDriverGetRegistryPath(WdfGetDriver()));
  *RegistryPath = &c->RegistryPathStr;
  *Pdo = WdfDeviceWdmGetPhysicalDevice(dev);
  return STATUS_SUCCESS;
}

static NTSTATUS Mtk6366BatWmiQueryDataBlock(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                                        ULONG GuidIndex, ULONG InstanceIndex,
                                        ULONG InstanceCount, PULONG InstanceLengthArray,
                                        ULONG BufferAvail, PUCHAR Buffer) {
  WDFDEVICE dev = WdfWdmDeviceGetWdfDeviceHandle(DeviceObject);
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(dev);
  NTSTATUS st;
  UNREFERENCED_PARAMETER(InstanceIndex);
  UNREFERENCED_PARAMETER(InstanceCount);
  if (!c || !c->ClassData) {
    return WmiCompleteRequest(DeviceObject, Irp, STATUS_WMI_GUID_NOT_FOUND, 0, IO_NO_INCREMENT);
  }
  st = BatteryClassQueryWmiDataBlock(c->ClassData, DeviceObject, Irp, GuidIndex,
                                     InstanceLengthArray, BufferAvail, Buffer);
  if (st == STATUS_WMI_GUID_NOT_FOUND) {
    return WmiCompleteRequest(DeviceObject, Irp, st, 0, IO_NO_INCREMENT);
  }
  return st;
}

/* ==================== WDM Preprocess & Custom IOCTLs ==================== */

NTSTATUS Mtk6366BatWdmDeviceControl(WDFDEVICE Device, PIRP Irp) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(Device);
  if (c && c->ClassData) {
    NTSTATUS st = BatteryClassIoctl(c->ClassData, Irp);
    if (st != STATUS_NOT_SUPPORTED) {
      return st;
    }
  }
  IoSkipCurrentIrpStackLocation(Irp);
  return WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
}

NTSTATUS Mtk6366BatWdmSystemControl(WDFDEVICE Device, PIRP Irp) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(Device);
  if (c && c->ClassData && c->WmiRegistered) {
    SYSCTL_IRP_DISPOSITION disp = IrpForward;
    PDEVICE_OBJECT fdo = WdfDeviceWdmGetDeviceObject(Device);
    NTSTATUS st = BatteryClassSystemControl(c->ClassData, &c->WmiLibContext, fdo, Irp, &disp);
    if (disp == IrpProcessed) return st;
    if (disp == IrpNotCompleted) {
      Irp->IoStatus.Status = st;
      IoCompleteRequest(Irp, IO_NO_INCREMENT);
      return st;
    }
  }
  IoSkipCurrentIrpStackLocation(Irp);
  return WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
}

static void FillTelemetryLocked(const MTK_BAT_CONTEXT *c, MTK_BAT_TELEMETRY *t) {
  RtlZeroMemory(t, sizeof(*t));
  t->Version = MTK_BAT_TELEMETRY_VERSION;
  t->Size = sizeof(*t);
  t->SampleCount = c->Estimator.sample_count;
  t->Running = c->Running ? 1U : 0U;
  t->PwrapFault = c->PwrapDev.faulted;
  t->I2c5Fault = c->I2c5Dev.faulted;
  t->ChargerQuarantined = c->ChargerCtrl.quarantined;
  t->ProfileId = c->Estimator.profile_id;
  t->AnchorSource = c->Estimator.anchor_source;
  t->CarResyncCount = c->Estimator.car_resync_count;

  t->PowerState = c->WinStatus.power_state;
  t->SocPermille = c->WinStatus.soc_permille;
  t->SocPercent = c->WinStatus.soc_percent;
  t->OcvSocPermille = c->Estimator.ocv_soc_permille;
  t->OcvMvX10 = c->Estimator.ocv_mv_x10;
  t->FullChargedMwh = c->WinStatus.full_charged_mwh;
  t->RemainingMwh = c->WinStatus.remaining_mwh;
  t->VoltageMv = c->WinStatus.voltage_mv;
  t->RateMw = c->WinStatus.rate_mw;
  t->EstimatedSec = c->WinStatus.estimated_sec;

  t->BatAdcMv = c->LastPmic.vbat_mv;
  t->BatAdcRaw = c->LastPmic.vbat_raw;
  t->BatTempRaw = c->LastPmic.bat_temp_raw;
  t->BatTempMv = c->LastPmic.bat_temp_mv;
  t->BatTempDeciC = c->Estimator.last_sample.temp_deci_c;
  t->IbatMaX10 = c->LastPmic.ibat_ma_x10;
  t->CarUnits = c->LastPmic.car_units;
  t->VbatValid = c->Estimator.last_sample.vbat_valid;
  t->GaugeValid = c->Estimator.last_sample.gauge_valid;
  t->TempValid = c->Estimator.last_sample.temp_valid;
  t->RtcSocPct = c->LastPmic.rtc_soc_pct;
  t->Con0SocPct = c->LastPmic.con0_soc_pct;
  t->PersistLoaded = c->PersistLoaded ? 1U : 0U;
  t->PersistSaved = c->PersistSaved ? 1U : 0U;

  t->ChargerPolicyMode = (uint32_t)c->PolicyMode;
  t->JeitaZone = c->LastTarget.jeita_zone;
  t->ChargerValid = c->LastCharger.valid;
  t->ChipPn = c->LastCharger.chip_pn;
  t->ChipRev = c->LastCharger.chip_rev;
  t->VbusGd = c->LastCharger.vbus_gd;
  t->PgStat = c->LastCharger.pg_stat;
  t->VbusStat = c->LastCharger.vbus_stat;
  t->ChrgStat = c->LastCharger.chrg_stat;
  t->FaultReg = c->LastCharger.fault_reg;
  t->EnHiz = c->LastCharger.en_hiz;
  t->EnIlim = c->LastCharger.en_ilim;
  t->ChgConfig = c->LastCharger.chg_config;
  t->OtgConfig = c->LastCharger.otg_config;
  t->VdpmStat = c->LastCharger.vdpm_stat;
  t->IdpmStat = c->LastCharger.idpm_stat;
  t->ConvRate = c->LastCharger.conv_rate;
  t->WatchdogBits = c->LastCharger.watchdog_bits;
  t->VbusMv = c->LastCharger.vbus_mv;
  t->ChgVbatMv = c->LastCharger.vbat_mv;
  t->ChgVsysMv = c->LastCharger.vsys_mv;
  t->ChgIchgrMa = c->LastCharger.ichgr_ma;
  t->IinlimMa = c->LastCharger.iinlim_ma;
  t->IchgMa = c->LastCharger.ichg_ma;
  t->VregMv = c->LastCharger.vreg_mv;
  t->VindpmMv = c->LastCharger.vindpm_mv;
  t->AdaptiveIinlimMa = c->ChargerCtrl.adaptive_iinlim_ma;
  t->AdaptiveCeilingMa = c->ChargerCtrl.adaptive_ceiling_ma;
  t->ChargerWriteCount = c->ChargerCtrl.write_count;
  t->ChargerErrorCount = c->ChargerCtrl.error_count;
  t->PwrapTxCount = c->PwrapDev.tx_count;
  t->I2c5TxCount = c->I2c5Dev.tx_count;
  RtlCopyMemory(t->ChargerRawRegs, c->LastCharger.raw, SC89890H_REG_COUNT);

  t->AwDetected = c->TypecPd.detected;
  t->AwDeviceId = c->TypecPd.device_id;
  t->AwCc1Bc = c->TypecPd.cc1_bc_lvl;
  t->AwCc2Bc = c->TypecPd.cc2_bc_lvl;
  t->AwActiveCc = c->TypecPd.active_cc;
  t->AwVbusOk = c->TypecPd.vbus_ok;
  t->AwRpMa = c->TypecPd.rp_ma;
  t->PdAttempted = c->TypecPd.pd_attempted;
  t->PdContractOk = c->TypecPd.pd_contract_ok;
  t->PdPdoCount = c->TypecPd.pd_pdo_count;
  t->PdSelectedIdx = c->TypecPd.pd_selected_idx;
  t->PdMv = c->TypecPd.pd_mv;
  t->PdMa = c->TypecPd.pd_ma;
  RtlCopyMemory(t->PdSrcPdos, c->TypecPd.pd_src_pdos, sizeof(t->PdSrcPdos));
}

static BOOLEAN IsAllowedAudioPmicReg(uint16_t reg) {
  if ((reg & 1U) != 0U) return FALSE;
  if (reg == 0x0088U) return TRUE;                    /* MT6366 GPIO_DIR0 */
  if (reg >= 0x00D8U && reg <= 0x00E2U) return TRUE;  /* MT6366 GPIO_MODE2/3 */
  if (reg == 0x010CU) return TRUE;                    /* MT6366 TOP_CKPDN_CON0 */
  if (reg == 0x07ACU) return TRUE;                    /* MT6366 DCXO_CW14 */
  if (reg == 0x1AC4U) return TRUE;                    /* MT6366 LDO_VAUD28_CON0 */
  if (reg >= 0x2200U && reg <= 0x2492U) return TRUE;  /* MT6366 AUD_TOP/AFE/AUDENC/AUDDEC/ZCD */
  return FALSE;
}

static uint32_t EvaluateOtgSafetyLocked(MTK_BAT_CONTEXT *c);
static BOOLEAN DisableOtgBoostLocked(MTK_BAT_CONTEXT *c);
static BOOLEAN EnableOtgBoostLocked(MTK_BAT_CONTEXT *c, uint32_t *outDeny);
static VOID FillOtgRespLocked(MTK_BAT_CONTEXT *c, uint32_t ok, uint32_t deny, MTK_BAT_USB_OTG_RESP *resp);

#ifndef MTK_BAT_VM_TEST
static NTSTATUS Mtk6366BatReadGpuRailsLocked(MTK_BAT_CONTEXT *c, MTK_BAT_GPU_RAILS_RESP *sample) {
  if (!c->Running || !c->PwrapVa || c->PwrapDev.faulted) return STATUS_DEVICE_NOT_READY;
  RtlZeroMemory(sample, sizeof(*sample));
  if (Mt6366PwrapRead16(&c->PwrapDev, 0x1508U, &sample->VgpuEnable) &&
      Mt6366PwrapRead16(&c->PwrapDev, 0x1526U, &sample->VgpuSelector) &&
      Mt6366PwrapRead16(&c->PwrapDev, 0x1520U, &sample->VgpuStatus) &&
      Mt6366PwrapRead16(&c->PwrapDev, 0x1BC8U, &sample->VsramEnable) &&
      Mt6366PwrapRead16(&c->PwrapDev, 0x1BF4U, &sample->VsramSelector) &&
      Mt6366PwrapRead16(&c->PwrapDev, 0x1BE2U, &sample->VsramActiveSelector) &&
      Mt6366PwrapRead16(&c->PwrapDev, 0x1BE4U, &sample->VsramStatus)) {
    sample->Version = MTK_BAT_GPU_RAILS_VERSION;
    sample->Size = sizeof(*sample);
    sample->SampleQpc = (uint64_t)KeQueryPerformanceCounter(NULL).QuadPart;
    return STATUS_SUCCESS;
  }
  return STATUS_IO_DEVICE_ERROR;
}

static NTSTATUS Mtk6366BatReadGpuRails(MTK_BAT_CONTEXT *c, MTK_BAT_GPU_RAILS_RESP *response) {
  LONGLONG nowait = 0;
  MTK_BAT_GPU_RAILS_RESP sample;
  if (WdfWaitLockAcquire(c->Lock, &nowait) != STATUS_SUCCESS) return STATUS_DEVICE_BUSY;
  NTSTATUS status = Mtk6366BatReadGpuRailsLocked(c, &sample);
  WdfWaitLockRelease(c->Lock);
  if (NT_SUCCESS(status)) *response = sample;
  return status;
}

static BOOLEAN Mtk6366BatGpuRailsHealthy(const MTK_BAT_GPU_RAILS_RESP *s, ULONG *vgpuSelOut, ULONG *vsramSelOut) {
  const ULONG vgpuSel = s->VgpuSelector & 0x7fu;
  const ULONG vsramSel = s->VsramSelector & 0x7fu;
  const ULONG active = (s->VsramActiveSelector >> 8) & 0x7fu;
  if (s->VgpuEnable == MAXUSHORT || s->VgpuStatus == MAXUSHORT ||
      s->VsramEnable == MAXUSHORT || s->VsramStatus == MAXUSHORT ||
      !(s->VgpuEnable & s->VgpuStatus & s->VsramEnable & s->VsramStatus & 1u) ||
      vsramSel != active) {
    return FALSE;
  }
  *vgpuSelOut = vgpuSel;
  *vsramSelOut = active;
  return TRUE;
}

static NTSTATUS Mtk6366BatStepGpuRailLocked(MTK_BAT_CONTEXT *c, uint16_t reg, uint16_t baseVal,
                                        ULONG newSel, MTK_BAT_GPU_RAILS_RESP *afterOut) {
  const uint16_t nextVal = (uint16_t)((baseVal & (uint16_t)~0x7Fu) | (uint16_t)(newSel & 0x7Fu));
  if (!Mt6366PwrapWrite16(&c->PwrapDev, reg, nextVal)) return STATUS_IO_DEVICE_ERROR;
  KeStallExecutionProcessor(50);
  for (ULONG poll = 0; poll < 20u; ++poll) {
    NTSTATUS st = Mtk6366BatReadGpuRailsLocked(c, afterOut);
    if (!NT_SUCCESS(st)) return st;
    ULONG obsGpu = 0, obsSram = 0;
    if (Mtk6366BatGpuRailsHealthy(afterOut, &obsGpu, &obsSram)) {
      const ULONG expectedObs = (reg == 0x1526U) ? obsGpu : obsSram;
      if (expectedObs == newSel) return STATUS_SUCCESS;
    }
    KeStallExecutionProcessor(10);
  }
  return STATUS_IO_DEVICE_ERROR;
}

static NTSTATUS Mtk6366BatSetGpuRails(MTK_BAT_CONTEXT *c, ULONG targetUv, MTK_BAT_GPU_RAILS_RESP *afterOut) {
  if (targetUv < RENNSPROJECT_MT6789_GPU_RAIL_MIN_UV ||
      targetUv > RENNSPROJECT_MT6789_GPU_RAIL_MAX_UV ||
      ((targetUv - 500000u) % RENNSPROJECT_MT6789_GPU_RAIL_STEP_UV) != 0u) {
    return STATUS_INVALID_PARAMETER;
  }
  const ULONG targetSel = (targetUv - 500000u) / RENNSPROJECT_MT6789_GPU_RAIL_STEP_UV; /* 0x38..0x40 */
  LONGLONG timeout = WDF_REL_TIMEOUT_IN_MS(20);
  if (WdfWaitLockAcquire(c->Lock, &timeout) != STATUS_SUCCESS) return STATUS_DEVICE_BUSY;

  MTK_BAT_GPU_RAILS_RESP cur;
  NTSTATUS st = Mtk6366BatReadGpuRailsLocked(c, &cur);
  ULONG curGpu = 0, curSram = 0;
  if (NT_SUCCESS(st)) {
    if (!Mtk6366BatGpuRailsHealthy(&cur, &curGpu, &curSram) ||
        curGpu < 0x38u || curGpu > 0x40u || curSram < 0x38u || curSram > 0x40u ||
        curGpu != curSram) {
      st = STATUS_DEVICE_NOT_READY;
    } else if (targetSel > curGpu) {
      /* Ramp UP: raise VSRAM_GPU (0x1BF4) before VGPU (0x1526), 6.25 mV per step. */
      for (ULONG sel = curGpu + 1u; sel <= targetSel && NT_SUCCESS(st); ++sel) {
        st = Mtk6366BatStepGpuRailLocked(c, 0x1BF4U, cur.VsramSelector, sel, &cur);
        if (NT_SUCCESS(st))
          st = Mtk6366BatStepGpuRailLocked(c, 0x1526U, cur.VgpuSelector, sel, &cur);
      }
    } else if (targetSel < curGpu) {
      /* Ramp DOWN: lower VGPU (0x1526) before VSRAM_GPU (0x1BF4), 6.25 mV per step. */
      for (ULONG sel = curGpu; sel > targetSel && NT_SUCCESS(st); --sel) {
        const ULONG nextSel = sel - 1u;
        st = Mtk6366BatStepGpuRailLocked(c, 0x1526U, cur.VgpuSelector, nextSel, &cur);
        if (NT_SUCCESS(st))
          st = Mtk6366BatStepGpuRailLocked(c, 0x1BF4U, cur.VsramSelector, nextSel, &cur);
      }
    }
  }
  WdfWaitLockRelease(c->Lock);
  if (NT_SUCCESS(st)) *afterOut = cur;
  return st;
}

static VOID Mtk6366BatQueryGpuRails(PVOID context, PVOID argument1, PVOID argument2) {
  RENNSPROJECT_MT6789_GPU_RAILS_QUERY *query = argument1;
  if (query == NULL || query->Size != sizeof(*query)) return;
  if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
    query->Status = STATUS_INVALID_DEVICE_STATE;
    return;
  }

  /* Age the snapshot from the first possible read so PWRAP latency counts. */
  const ULONGLONG start = (ULONGLONG)KeQueryPerformanceCounter(NULL).QuadPart;
  MTK_BAT_GPU_RAILS_RESP sample;
  if (argument2 != NULL) {
    RENNSPROJECT_MT6789_GPU_RAILS_SET *req = argument2;
    if (req->Magic != RENNSPROJECT_MT6789_GPU_RAILS_SET_MAGIC || req->Size != sizeof(*req)) {
      query->Status = STATUS_INVALID_PARAMETER;
      return;
    }
    req->Status = Mtk6366BatSetGpuRails(context, req->TargetUv, &sample);
    query->Status = req->Status;
    if (query->Status != STATUS_SUCCESS) return;
  } else {
    query->Status = Mtk6366BatReadGpuRails(context, &sample);
    if (query->Status != STATUS_SUCCESS) return;
  }

  ULONG vgpuSel = 0, vsramSel = 0;
  if (!Mtk6366BatGpuRailsHealthy(&sample, &vgpuSel, &vsramSel)) {
    query->Status = STATUS_DEVICE_NOT_READY;
    return;
  }
  query->SampleQpc = start;
  query->VgpuSetUv = 500000u + 6250u * vgpuSel;
  query->VsramActiveUv = 500000u + 6250u * vsramSel;
}

static VOID Mtk6366BatPublishGpuRails(MTK_BAT_CONTEXT *c) {
  DECLARE_CONST_UNICODE_STRING(name, RENNSPROJECT_MT6789_GPU_RAILS_CALLBACK);
  OBJECT_ATTRIBUTES attributes;
  InitializeObjectAttributes(&attributes, (PUNICODE_STRING)&name,
                             OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE | OBJ_PERMANENT, NULL, NULL);
  PCALLBACK_OBJECT callback = NULL;
  if (!NT_SUCCESS(ExCreateCallback(&callback, &attributes, TRUE, FALSE))) return;
  HANDLE handle;
  const NTSTATUS status = ObOpenObjectByPointer(callback, OBJ_KERNEL_HANDLE, NULL,
                                                0, NULL, KernelMode, &handle);
  /* ExCreateCallback closes its own handle. Keep the name published through
   * our kernel handle, and let the object manager unlink it on last close. */
  ObMakeTemporaryObject(callback);
  if (!NT_SUCCESS(status)) {
    ObDereferenceObject(callback);
    return;
  }
  PVOID registration = ExRegisterCallback(callback, Mtk6366BatQueryGpuRails, c);
  ObDereferenceObject(callback);
  if (registration == NULL) {
    ZwClose(handle);
    return;
  }
  c->GpuRailHandle = handle;
  c->GpuRailRegistration = registration;
}
#endif

VOID Mtk6366BatIoDeviceControl(WDFQUEUE Queue, WDFREQUEST Request,
                           size_t OutputBufferLength, size_t InputBufferLength,
                           ULONG IoControlCode) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(WdfIoQueueGetDevice(Queue));
  NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
  size_t bytes = 0;
  BOOLEAN notify = FALSE;

  switch (IoControlCode) {
    case IOCTL_MTK_BAT_GET_POLL_DIAG: {
      MTK_BAT_POLL_DIAG *out = NULL;
      st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID *)&out, NULL);
      if (NT_SUCCESS(st)) {
        out->Version = MTK_BAT_POLL_DIAG_VERSION;
        out->Size = sizeof(*out);
        out->Ticks = (uint32_t)InterlockedCompareExchange(&c->PollTicks, 0, 0);
        out->Runs = (uint32_t)InterlockedCompareExchange(&c->PollRuns, 0, 0);
        out->Updates = (uint32_t)InterlockedCompareExchange(&c->PollUpdates, 0, 0);
        out->NotifyBegin = (uint32_t)InterlockedCompareExchange(&c->PollNotifyBegin, 0, 0);
        out->NotifyEnd = (uint32_t)InterlockedCompareExchange(&c->PollNotifyEnd, 0, 0);
        out->Pending = (uint32_t)InterlockedCompareExchange(&c->PollQueued, 0, 0);
        bytes = sizeof(*out);
      }
      break;
    }
    case IOCTL_MTK_BAT_GET_TELEMETRY: {
      MTK_BAT_TELEMETRY *out = NULL;
      if (OutputBufferLength < sizeof(MTK_BAT_TELEMETRY)) {
        st = STATUS_BUFFER_TOO_SMALL;
        break;
      }
      st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MTK_BAT_TELEMETRY), (PVOID *)&out, NULL);
      if (NT_SUCCESS(st)) {
        WdfWaitLockAcquire(c->Lock, NULL);
        FillTelemetryLocked(c, out);
        WdfWaitLockRelease(c->Lock);
        bytes = sizeof(MTK_BAT_TELEMETRY);
      }
      break;
    }
    case IOCTL_MTK_BAT_SET_CHARGER_POLICY: {
      MTK_BAT_POLICY_REQUEST *req = NULL;
      if (InputBufferLength < sizeof(MTK_BAT_POLICY_REQUEST)) {
        st = STATUS_BUFFER_TOO_SMALL;
        break;
      }
      st = WdfRequestRetrieveInputBuffer(Request, sizeof(MTK_BAT_POLICY_REQUEST), (PVOID *)&req, NULL);
      if (NT_SUCCESS(st)) {
        if (req->PolicyMode > (uint32_t)SC89890H_CHG_POLICY_READ_ONLY) {
          st = STATUS_INVALID_PARAMETER;
        } else {
          MTK_BAT_HW_SAMPLE sample;
          WdfWaitLockAcquire(c->Lock, NULL);
          c->PolicyMode = (MTK_BAT_CHARGER_POLICY_MODE)req->PolicyMode;
          c->ChargerCtrl.prev_vbus_gd = 0U;
          c->ChargerCtrl.adaptive_iinlim_ma = 500U;
          c->ChargerCtrl.adaptive_ceiling_ma = 1500U;
          c->ChargerCtrl.stable_ticks = 0U;
          if (c->Running && SampleHardwareLocked(c, &sample)) {
            Mtk6366BatEstUpdate(&c->Estimator, &sample);
            Mtk6366BatEstBuildWindowsStatus(&c->Estimator, &c->WinStatus);
            SavePersistedState(c);
            notify = ShouldNotifyClassDriverLocked(c);
          }
          WdfWaitLockRelease(c->Lock);
          st = STATUS_SUCCESS;
        }
      }
      break;
    }
    case IOCTL_MTK_BAT_REANCHOR_OCV: {
      MTK_BAT_HW_SAMPLE sample;
      WdfWaitLockAcquire(c->Lock, NULL);
      if (c->Running && SampleHardwareLocked(c, &sample) &&
          Mtk6366BatEstForceReanchorOcv(&c->Estimator, &sample)) {
        Mtk6366BatEstBuildWindowsStatus(&c->Estimator, &c->WinStatus);
        SavePersistedState(c);
        notify = TRUE;
        st = STATUS_SUCCESS;
      } else {
        st = STATUS_DEVICE_NOT_READY;
      }
      WdfWaitLockRelease(c->Lock);
      break;
    }
    case IOCTL_MTK_BAT_SET_PROFILE_ID: {
      MTK_BAT_PROFILE_REQUEST *req = NULL;
      if (InputBufferLength < sizeof(MTK_BAT_PROFILE_REQUEST)) {
        st = STATUS_BUFFER_TOO_SMALL;
        break;
      }
      st = WdfRequestRetrieveInputBuffer(Request, sizeof(MTK_BAT_PROFILE_REQUEST), (PVOID *)&req, NULL);
      if (NT_SUCCESS(st)) {
        if (req->ProfileId > 1U) {
          st = STATUS_INVALID_PARAMETER;
        } else {
          MTK_BAT_HW_SAMPLE sample;
          WdfWaitLockAcquire(c->Lock, NULL);
          c->ProfileId = req->ProfileId;
          if (c->Running && SampleHardwareLocked(c, &sample) &&
              Mtk6366BatEstInit(&c->Estimator, c->ProfileId, NULL, &sample)) {
            Mtk6366BatEstBuildWindowsStatus(&c->Estimator, &c->WinStatus);
            SavePersistedState(c);
            notify = TRUE;
            st = STATUS_SUCCESS;
          } else {
            st = STATUS_DEVICE_NOT_READY;
          }
          WdfWaitLockRelease(c->Lock);
        }
      }
      break;
    }
    case IOCTL_MTK_BAT_AUDIO_PWRAP_RW: {
      MTK_BAT_AUDIO_PWRAP_REQ *req = NULL;
      MTK_BAT_AUDIO_PWRAP_RESP *resp = NULL;
      uint16_t reg, val;
      uint8_t isWrite;
      if (InputBufferLength < sizeof(MTK_BAT_AUDIO_PWRAP_REQ) ||
          OutputBufferLength < sizeof(MTK_BAT_AUDIO_PWRAP_RESP)) {
        st = STATUS_BUFFER_TOO_SMALL;
        break;
      }
      st = WdfRequestRetrieveInputBuffer(Request, sizeof(MTK_BAT_AUDIO_PWRAP_REQ), (PVOID *)&req, NULL);
      if (!NT_SUCCESS(st)) break;
      st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MTK_BAT_AUDIO_PWRAP_RESP), (PVOID *)&resp, NULL);
      if (!NT_SUCCESS(st)) break;
      /* Copy request fields BEFORE writing output (METHOD_BUFFERED shares buffer). */
      reg = req->Reg;
      val = req->Value;
      isWrite = req->IsWrite;
      if (!IsAllowedAudioPmicReg(reg)) {
        st = STATUS_ACCESS_DENIED;
        break;
      }
      WdfWaitLockAcquire(c->Lock, NULL);
      resp->Value = 0U;
      resp->StatusOk = 0U;
      if (c->Running && !c->PwrapDev.faulted) {
#ifdef MTK_BAT_VM_TEST
        resp->Value = isWrite ? val : 0U;
        resp->StatusOk = 1U;
        st = STATUS_SUCCESS;
#else
        if (isWrite) {
          if (Mt6366PwrapWrite16(&c->PwrapDev, reg, val)) {
            resp->Value = val;
            resp->StatusOk = 1U;
            st = STATUS_SUCCESS;
          } else {
            st = STATUS_IO_DEVICE_ERROR;
          }
        } else {
          uint16_t rd = 0U;
          if (Mt6366PwrapRead16(&c->PwrapDev, reg, &rd)) {
            resp->Value = rd;
            resp->StatusOk = 1U;
            st = STATUS_SUCCESS;
          } else {
            st = STATUS_IO_DEVICE_ERROR;
          }
        }
#endif
      } else {
        st = STATUS_DEVICE_NOT_READY;
      }
      WdfWaitLockRelease(c->Lock);
      if (NT_SUCCESS(st)) {
        bytes = sizeof(MTK_BAT_AUDIO_PWRAP_RESP);
      }
      break;
    }
    case IOCTL_MTK_BAT_USB_OTG_CTRL: {
      MTK_BAT_USB_OTG_REQ *req = NULL;
      MTK_BAT_USB_OTG_RESP *resp = NULL;
      uint32_t op;
      if (InputBufferLength < sizeof(MTK_BAT_USB_OTG_REQ) ||
          OutputBufferLength < sizeof(MTK_BAT_USB_OTG_RESP)) {
        st = STATUS_BUFFER_TOO_SMALL;
        break;
      }
      st = WdfRequestRetrieveInputBuffer(Request, sizeof(MTK_BAT_USB_OTG_REQ), (PVOID *)&req, NULL);
      if (!NT_SUCCESS(st)) break;
      st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MTK_BAT_USB_OTG_RESP), (PVOID *)&resp, NULL);
      if (!NT_SUCCESS(st)) break;
      op = req->Op; /* Copy before writing shared METHOD_BUFFERED buffer */
      WdfWaitLockAcquire(c->Lock, NULL);
      if (!c->Running) {
        FillOtgRespLocked(c, 0U, MTK_BAT_OTG_DENY_QUARANTINED, resp);
        st = STATUS_DEVICE_NOT_READY;
      } else if (op == MTK_BAT_OTG_OP_STATUS) {
        uint32_t deny = EvaluateOtgSafetyLocked(c);
        FillOtgRespLocked(c, 1U, deny, resp);
        st = STATUS_SUCCESS;
      } else if (op == MTK_BAT_OTG_OP_ENABLE_5V) {
        uint32_t deny = MTK_BAT_OTG_ALLOW;
        BOOLEAN ok = EnableOtgBoostLocked(c, &deny);
        FillOtgRespLocked(c, ok ? 1U : 0U, deny, resp);
        st = STATUS_SUCCESS; /* Caller inspects StatusOk & DenyReason */
      } else if (op == MTK_BAT_OTG_OP_DISABLE_5V) {
        BOOLEAN ok = DisableOtgBoostLocked(c);
        FillOtgRespLocked(c, ok ? 1U : 0U, MTK_BAT_OTG_ALLOW, resp);
        st = STATUS_SUCCESS;
      } else {
        st = STATUS_INVALID_PARAMETER;
      }
      WdfWaitLockRelease(c->Lock);
      if (NT_SUCCESS(st)) {
        bytes = sizeof(MTK_BAT_USB_OTG_RESP);
      }
      break;
    }
    case IOCTL_MTK_BAT_READ_PMIC_KEYS: {
      MTK_BAT_PMIC_KEYS_RESP *resp = NULL;
      if (OutputBufferLength < sizeof(MTK_BAT_PMIC_KEYS_RESP)) {
        st = STATUS_BUFFER_TOO_SMALL;
        break;
      }
      st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MTK_BAT_PMIC_KEYS_RESP), (PVOID *)&resp, NULL);
      if (!NT_SUCCESS(st)) break;
      WdfWaitLockAcquire(c->Lock, NULL);
      resp->TopStatus = 0xFFFFU;
      resp->StatusOk = 0U;
      resp->SampleSeq = c->PmicKeyReadSeq;
      if (c->Running && !c->PwrapDev.faulted) {
#ifdef MTK_BAT_VM_TEST
        resp->TopStatus = 0xFFFFU;
        resp->StatusOk = 1U;
        c->PmicKeyReadSeq++;
        resp->SampleSeq = c->PmicKeyReadSeq;
        st = STATUS_SUCCESS;
#else
        uint16_t topStatus = 0xFFFFU;
        /* Strictly read-only read of MT6366/MT6358 TOPSTATUS (0x0028). */
        if (Mt6366PwrapRead16(&c->PwrapDev, 0x0028U, &topStatus)) {
          resp->TopStatus = topStatus;
          resp->StatusOk = 1U;
          c->PmicKeyReadSeq++;
          resp->SampleSeq = c->PmicKeyReadSeq;
          st = STATUS_SUCCESS;
        } else {
          st = STATUS_IO_DEVICE_ERROR;
        }
#endif
      } else {
        st = STATUS_DEVICE_NOT_READY;
      }
      WdfWaitLockRelease(c->Lock);
      if (NT_SUCCESS(st)) {
        bytes = sizeof(MTK_BAT_PMIC_KEYS_RESP);
      }
      break;
    }
    case IOCTL_MTK_BAT_READ_GPU_RAILS: {
#ifdef MTK_BAT_VM_TEST
      st = STATUS_NOT_SUPPORTED;
#else
      MTK_BAT_GPU_RAILS_RESP *resp = NULL;
      st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*resp), (PVOID *)&resp, NULL);
      if (NT_SUCCESS(st)) st = Mtk6366BatReadGpuRails(c, resp);
      if (st == STATUS_SUCCESS) bytes = sizeof(*resp);
#endif
      break;
    }
    case IOCTL_MTK_BAT_SET_GPU_RAILS: {
#ifdef MTK_BAT_VM_TEST
      st = STATUS_NOT_SUPPORTED;
#else
      MTK_BAT_SET_GPU_RAILS_REQ *req = NULL;
      MTK_BAT_GPU_RAILS_RESP *resp = NULL;
      st = WdfRequestRetrieveInputBuffer(Request, sizeof(*req), (PVOID *)&req, NULL);
      if (NT_SUCCESS(st)) {
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*resp), (PVOID *)&resp, NULL);
      }
      if (NT_SUCCESS(st)) {
        if (req->Magic != MTK_BAT_SET_GPU_RAILS_MAGIC) {
          st = STATUS_INVALID_PARAMETER;
        } else {
          MTK_BAT_GPU_RAILS_RESP sample = {0};
          st = Mtk6366BatSetGpuRails(c, req->TargetUv, &sample);
          if (st == STATUS_SUCCESS) {
            *resp = sample;
            bytes = sizeof(*resp);
          }
        }
      }
#endif
      break;
    }
    default:
      st = STATUS_INVALID_DEVICE_REQUEST;
      break;
  }

  if (notify && c->ClassData) {
    WdfWaitLockAcquire(c->Lock, NULL);
    c->LastNotifiedPowerState = c->WinStatus.power_state;
    c->LastNotifiedPercent = c->WinStatus.soc_percent;
    WdfWaitLockRelease(c->Lock);
    BatteryClassStatusNotify(c->ClassData);
  }
  WdfRequestCompleteWithInformation(Request, st, bytes);
}

/* ==================== Safety-Gated SC89890H 5V OTG Boost Control ==================== */

static uint32_t EvaluateOtgSafetyLocked(MTK_BAT_CONTEXT *c) {
  uint32_t soc = c->WinStatus.soc_percent;
  uint32_t vbat = c->LastPmic.vbat_valid ? c->LastPmic.vbat_mv : c->LastCharger.vbat_mv;
  if (!c->LastCharger.valid || c->LastCharger.chip_pn != MTK_BAT_SC89890H_EXPECTED_PN) {
    return MTK_BAT_OTG_DENY_BAD_CHIP;
  }
  if (c->ChargerCtrl.quarantined || c->I2c5Dev.faulted) {
    return MTK_BAT_OTG_DENY_QUARANTINED;
  }
  if ((c->LastCharger.fault_reg & 0x78U) != 0U) {
    return MTK_BAT_OTG_DENY_CHG_FAULT;
  }
  if (c->LastTarget.jeita_zone == MTK_BAT_JEITA_COLD || c->LastTarget.jeita_zone == MTK_BAT_JEITA_HOT) {
    return MTK_BAT_OTG_DENY_JEITA_FAULT;
  }
  /* Never back-power an external PC or wall charger! */
  if (c->LastCharger.vbus_gd && !c->LastCharger.otg_config && !c->OtgLeaseActive) {
    return MTK_BAT_OTG_DENY_EXT_VBUS;
  }
  if (soc < 10U) {
    return MTK_BAT_OTG_DENY_LOW_SOC;
  }
  if (vbat < 3500U) {
    return MTK_BAT_OTG_DENY_LOW_VBAT;
  }
  return MTK_BAT_OTG_ALLOW;
}

static BOOLEAN DisableOtgBoostLocked(MTK_BAT_CONTEXT *c) {
  uint8_t r03 = 0U, v = 0U;
  if (!c) return FALSE;
  c->OtgLeaseActive = FALSE;
#ifdef MTK_BAT_VM_TEST
  c->LastCharger.otg_config = 0U;
  c->LastCharger.chg_config = 1U;
  return TRUE;
#else
  if (!c->I2c5Va || c->I2c5Dev.faulted) return FALSE;
  if (!Sc89890hI2c5Sc8989xReadByte(&c->I2c5Dev, 0x03U, &r03)) return FALSE;
  /* Exact stock sc8989x_set_otg(0) order: clear OTG (bit 5), then restore CHG (bit 4) */
  v = (uint8_t)(r03 & ~(0x20U | 0x40U));
  if (!Sc89890hI2c5Sc8989xWriteByte(&c->I2c5Dev, 0x03U, v)) return FALSE;
  v = (uint8_t)(v | 0x10U);
  if (!Sc89890hI2c5Sc8989xWriteByte(&c->I2c5Dev, 0x03U, v)) return FALSE;
  if (!Sc89890hI2c5Sc8989xReadByte(&c->I2c5Dev, 0x03U, &r03) || (r03 & 0x20U) != 0U) return FALSE;
  c->LastCharger.otg_config = 0U;
  c->LastCharger.chg_config = (uint8_t)((r03 >> 4) & 1U);
  c->LastCharger.raw[0x03] = r03;
  c->ChargerCtrl.write_count += 2U;
  return TRUE;
#endif
}

static BOOLEAN EnableOtgBoostLocked(MTK_BAT_CONTEXT *c, uint32_t *outDeny) {
  uint32_t deny = EvaluateOtgSafetyLocked(c);
  uint8_t r03 = 0U, v = 0U;
  if (outDeny) *outDeny = deny;
  if (deny != MTK_BAT_OTG_ALLOW) return FALSE;
#ifdef MTK_BAT_VM_TEST
  c->OtgLeaseActive = TRUE;
  c->LastCharger.otg_config = 1U;
  c->LastCharger.chg_config = 0U;
  return TRUE;
#else
  if (!c->I2c5Va || c->I2c5Dev.faulted) {
    if (outDeny) *outDeny = MTK_BAT_OTG_DENY_QUARANTINED;
    return FALSE;
  }
  /* Exact stock sc8989x_set_otg(1) + recovery capture order:
   *   1. REG0A = 0xC3 (5.15V boost voltage, 1.2A current limit)
   *   2. REG03: clear CHG_CONFIG (0x10) & WD_RESET (0x40)
   *   3. REG03: set OTG_CONFIG (0x20), verify readback */
  if (!Sc89890hI2c5Sc8989xWriteByte(&c->I2c5Dev, 0x0AU, 0xC3U)) return FALSE;
  if (!Sc89890hI2c5Sc8989xReadByte(&c->I2c5Dev, 0x03U, &r03)) return FALSE;
  v = (uint8_t)(r03 & ~(0x10U | 0x40U));
  if (!Sc89890hI2c5Sc8989xWriteByte(&c->I2c5Dev, 0x03U, v)) return FALSE;
  v = (uint8_t)(v | 0x20U);
  if (!Sc89890hI2c5Sc8989xWriteByte(&c->I2c5Dev, 0x03U, v)) return FALSE;
  if (!Sc89890hI2c5Sc8989xReadByte(&c->I2c5Dev, 0x03U, &r03) || (r03 & 0x30U) != 0x20U) {
    (void)DisableOtgBoostLocked(c);
    return FALSE;
  }
  c->OtgLeaseActive = TRUE;
  c->LastCharger.otg_config = 1U;
  c->LastCharger.chg_config = 0U;
  c->LastCharger.raw[0x03] = r03;
  c->LastCharger.raw[0x0A] = 0xC3U;
  c->ChargerCtrl.write_count += 3U;
  return TRUE;
#endif
}

static VOID FillOtgRespLocked(MTK_BAT_CONTEXT *c, uint32_t ok, uint32_t deny, MTK_BAT_USB_OTG_RESP *resp) {
  RtlZeroMemory(resp, sizeof(*resp));
  resp->StatusOk   = ok;
  resp->DenyReason = deny;
  resp->OtgActive  = (c->OtgLeaseActive || c->LastCharger.otg_config) ? 1U : 0U;
  resp->VbusGd     = c->LastCharger.vbus_gd;
  resp->VbusMv     = c->LastCharger.vbus_mv;
  resp->SocPercent = c->WinStatus.soc_percent;
  resp->VbatMv     = c->LastPmic.vbat_valid ? c->LastPmic.vbat_mv : c->LastCharger.vbat_mv;
  resp->ChipPn     = c->LastCharger.chip_pn;
  resp->Reg03      = c->LastCharger.raw[0x03];
  resp->Reg0A      = c->LastCharger.raw[0x0A];
  resp->AwDetected = c->TypecPd.detected;
}

/* ==================== Polling Timer & PnP Lifecycle ==================== */

VOID Mtk6366BatPollTimer(WDFTIMER Timer) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(WdfTimerGetParentObject(Timer));
  InterlockedIncrement(&c->PollTicks);
  if (InterlockedCompareExchange(&c->PollQueued, 1, 0) == 0) {
    WdfWorkItemEnqueue(c->PollWork);
  }
}

VOID Mtk6366BatPollWorker(WDFWORKITEM WorkItem) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(WdfWorkItemGetParentObject(WorkItem));
  MTK_BAT_HW_SAMPLE sample;
  BOOLEAN notify = FALSE;

  InterlockedIncrement(&c->PollRuns);
  WdfWaitLockAcquire(c->Lock, NULL);
  if (!c->Running) {
    WdfWaitLockRelease(c->Lock);
    InterlockedExchange(&c->PollQueued, 0);
    return;
  }

  if (SampleHardwareLocked(c, &sample)) {
    if (!c->Estimator.initialized) {
      Mtk6366BatEstInit(&c->Estimator, c->ProfileId, NULL, &sample);
    } else {
      Mtk6366BatEstUpdate(&c->Estimator, &sample);
    }
    if (Mtk6366BatEstBuildWindowsStatus(&c->Estimator, &c->WinStatus)) {
      InterlockedIncrement(&c->PollUpdates);
      /* Automatic 5V OTG brownout/thermal cutoff */
      if (c->OtgLeaseActive && EvaluateOtgSafetyLocked(c) != MTK_BAT_OTG_ALLOW) {
        (void)DisableOtgBoostLocked(c);
      }
      if (ShouldNotifyClassDriverLocked(c)) {
        c->LastNotifiedPowerState = c->WinStatus.power_state;
        c->LastNotifiedPercent = c->WinStatus.soc_percent;
        notify = TRUE;
      }
      c->TicksSinceSave++;
      if (c->TicksSinceSave >= MTK_BAT_PERSIST_TICKS) {
        SavePersistedState(c);
        c->TicksSinceSave = 0U;
      }
    }
  }

  WdfWaitLockRelease(c->Lock);

  if (notify && c->ClassData) {
    InterlockedIncrement(&c->PollNotifyBegin);
    BatteryClassStatusNotify(c->ClassData);
    InterlockedIncrement(&c->PollNotifyEnd);
  }
  InterlockedExchange(&c->PollQueued, 0);
}

NTSTATUS Mtk6366BatPrepareHardware(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(Device);
  MTK_BAT_PERSIST_STATE persisted;
  MTK_BAT_HW_SAMPLE initialSample;
  BATTERY_MINIPORT_INFO_V1_1 bci;
  BOOLEAN havePersist = FALSE;
  NTSTATUS st;
  UNREFERENCED_PARAMETER(Raw);

  if (!VerifyMT6789Board()) return STATUS_NOT_SUPPORTED;

#ifndef MTK_BAT_VM_TEST
  {
    ULONG i, n = WdfCmResourceListGetCount(Translated);
    PHYSICAL_ADDRESS pwrapPa = {0}, i2c5Pa = {0}, i2c6Pa = {0};
    BOOLEAN havePwrap = FALSE, haveI2c5 = FALSE, haveI2c6 = FALSE;
    for (i = 0; i < n; ++i) {
      PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(Translated, i);
      if (!d || d->Type != CmResourceTypeMemory) continue;
      if (d->u.Memory.Length != MTK_BAT_MMIO_LENGTH) return STATUS_DEVICE_CONFIGURATION_ERROR;
      if ((ULONGLONG)d->u.Memory.Start.QuadPart == MT6366_PWRAP_PHYS_BASE && !havePwrap) {
        pwrapPa = d->u.Memory.Start;
        havePwrap = TRUE;
      } else if ((ULONGLONG)d->u.Memory.Start.QuadPart == SC89890H_I2C5_PHYS_BASE && !haveI2c5) {
        i2c5Pa = d->u.Memory.Start;
        haveI2c5 = TRUE;
      } else if ((ULONGLONG)d->u.Memory.Start.QuadPart == AW35615_I2C6_PHYS_BASE && !haveI2c6) {
        i2c6Pa = d->u.Memory.Start;
        haveI2c6 = TRUE;
      } else {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
      }
    }
    if (!havePwrap || !haveI2c5) return STATUS_DEVICE_CONFIGURATION_ERROR;

    c->PwrapVa = (PUCHAR)MmMapIoSpaceEx(pwrapPa, MTK_BAT_MMIO_LENGTH, PAGE_READWRITE | PAGE_NOCACHE);
    if (!c->PwrapVa) return STATUS_INSUFFICIENT_RESOURCES;
    c->I2c5Va = (PUCHAR)MmMapIoSpaceEx(i2c5Pa, MTK_BAT_MMIO_LENGTH, PAGE_READWRITE | PAGE_NOCACHE);
    if (!c->I2c5Va) {
      MmUnmapIoSpace(c->PwrapVa, MTK_BAT_MMIO_LENGTH);
      c->PwrapVa = NULL;
      return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (haveI2c6) {
      c->I2c6Va = (PUCHAR)MmMapIoSpaceEx(i2c6Pa, MTK_BAT_MMIO_LENGTH, PAGE_READWRITE | PAGE_NOCACHE);
      /* Optional AW35615 bus: if mapping fails, battery & SC89890H still run safely. */
    }
  }
#else
  UNREFERENCED_PARAMETER(Translated);
#endif

  {
    MTK_BAT_MMIO_OPS pwrapOps, i2c5Ops, i2c6Ops;
    RtlZeroMemory(&pwrapOps, sizeof(pwrapOps));
    pwrapOps.ctx = c->PwrapVa;
    pwrapOps.read32 = MmioRead32;
    pwrapOps.write32 = MmioWrite32;
    pwrapOps.stall_us = KernelStallUs;
    Mt6366PwrapInit(&c->PwrapDev, &pwrapOps);

    RtlZeroMemory(&i2c5Ops, sizeof(i2c5Ops));
    i2c5Ops.ctx = c->I2c5Va;
    i2c5Ops.read16 = MmioRead16;
    i2c5Ops.write16 = MmioWrite16;
    i2c5Ops.read8 = MmioRead8;
    i2c5Ops.write8 = MmioWrite8;
    i2c5Ops.stall_us = KernelStallUs;
    Sc89890hI2c5Init(&c->I2c5Dev, &i2c5Ops);

    if (c->I2c6Va != NULL) {
      RtlZeroMemory(&i2c6Ops, sizeof(i2c6Ops));
      i2c6Ops.ctx = c->I2c6Va;
      i2c6Ops.read16 = MmioRead16;
      i2c6Ops.write16 = MmioWrite16;
      i2c6Ops.read8 = MmioRead8;
      i2c6Ops.write8 = MmioWrite8;
      i2c6Ops.stall_us = KernelStallUs;
      Sc89890hI2c5Init(&c->I2c6Dev, &i2c6Ops);
    }
  }

  WdfWaitLockAcquire(c->Lock, NULL);
  c->ProfileId = 1U; /* Default battery1 per MT6789 stock pstore selector */
  c->PolicyMode = SC89890H_CHG_POLICY_AUTO;
  RtlZeroMemory(&persisted, sizeof(persisted));
  if (LoadPersistedState(Device, &persisted)) {
    havePersist = TRUE;
    c->PersistLoaded = TRUE;
    c->ProfileId = persisted.profile_id;
    if (persisted.charger_policy_mode <= (uint32_t)SC89890H_CHG_POLICY_READ_ONLY) {
      c->PolicyMode = (MTK_BAT_CHARGER_POLICY_MODE)persisted.charger_policy_mode;
    }
  }

  {
    ULONG attempt;
    BOOLEAN sampled = FALSE;
    for (attempt = 0; attempt < 3U; ++attempt) {
      if (SampleHardwareLocked(c, &initialSample)) {
        sampled = TRUE;
        break;
      }
      c->PwrapDev.faulted = 0U;
      c->I2c5Dev.faulted = 0U;
      KernelStallUs(NULL, 50000U);
    }
    if (!sampled) {
      WdfWaitLockRelease(c->Lock);
      return STATUS_DEVICE_HARDWARE_ERROR;
    }
  }
  if (!Mtk6366BatEstInit(&c->Estimator, c->ProfileId, havePersist ? &persisted : NULL, &initialSample)) {
    WdfWaitLockRelease(c->Lock);
    return STATUS_DEVICE_HARDWARE_ERROR;
  }
  Mtk6366BatEstBuildWindowsStatus(&c->Estimator, &c->WinStatus);
  c->BatteryTag = MTK_BAT_TAG_VALUE;
  c->LastNotifiedPowerState = c->WinStatus.power_state;
  c->LastNotifiedPercent = c->WinStatus.soc_percent;
  SavePersistedState(c);
  WdfWaitLockRelease(c->Lock);

  /* Register with Microsoft inbox battc.sys Battery Class Driver FIRST so
   * ClassData is ready before IoWMIRegistrationControl dispatches IRP_MN_REGINFO_EX. */
  RtlZeroMemory(&bci, sizeof(bci));
  bci.MajorVersion = BATTERY_CLASS_MAJOR_VERSION;
  bci.MinorVersion = BATTERY_CLASS_MINOR_VERSION_1;
  bci.Context = c;
  bci.QueryTag = Mtk6366BatQueryTag;
  bci.QueryInformation = Mtk6366BatQueryInformation;
  bci.SetInformation = Mtk6366BatSetInformation;
  bci.QueryStatus = Mtk6366BatQueryStatus;
  bci.SetStatusNotify = Mtk6366BatSetStatusNotify;
  bci.DisableStatusNotify = Mtk6366BatDisableStatusNotify;
  bci.Pdo = WdfDeviceWdmGetPhysicalDevice(Device);
  bci.DeviceName = NULL;
  bci.Fdo = WdfDeviceWdmGetDeviceObject(Device);

  st = BatteryClassInitializeDevice((PBATTERY_MINIPORT_INFO)&bci, &c->ClassData);
  if (!NT_SUCCESS(st)) {
    c->ClassData = NULL;
    return st;
  }

  /* Register WMI data provider (battc.sys supplies its own 8 standard battery
   * WMI GUIDs internally, so WmiLibContext keeps GuidCount=0/GuidList=NULL per WDK simbatt). */
  RtlZeroMemory(&c->WmiLibContext, sizeof(c->WmiLibContext));
  c->WmiLibContext.GuidCount = 0;
  c->WmiLibContext.GuidList = NULL;
  c->WmiLibContext.QueryWmiRegInfo = Mtk6366BatWmiQueryRegInfo;
  c->WmiLibContext.QueryWmiDataBlock = Mtk6366BatWmiQueryDataBlock;
  c->WmiRegistered = TRUE;
  if (!NT_SUCCESS(IoWMIRegistrationControl(WdfDeviceWdmGetDeviceObject(Device), WMIREG_ACTION_REGISTER))) {
    c->WmiRegistered = FALSE;
  }
#ifndef MTK_BAT_VM_TEST
  Mtk6366BatPublishGpuRails(c);
#endif
  return STATUS_SUCCESS;
}

NTSTATUS Mtk6366BatD0Entry(WDFDEVICE Device, WDF_POWER_DEVICE_STATE PreviousState) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(Device);
  UNREFERENCED_PARAMETER(PreviousState);
  WdfWaitLockAcquire(c->Lock, NULL);
  c->Running = TRUE;
  WdfWaitLockRelease(c->Lock);
  WdfTimerStart(c->PollTimer, WDF_REL_TIMEOUT_IN_MS(MTK_BAT_POLL_INTERVAL_MS));
  if (c->ClassData) BatteryClassStatusNotify(c->ClassData);
  return STATUS_SUCCESS;
}

NTSTATUS Mtk6366BatD0Exit(WDFDEVICE Device, WDF_POWER_DEVICE_STATE TargetState) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(Device);
  UNREFERENCED_PARAMETER(TargetState);
  WdfWaitLockAcquire(c->Lock, NULL);
  if (c->OtgLeaseActive || c->LastCharger.otg_config) {
    (void)DisableOtgBoostLocked(c);
  }
  c->Running = FALSE;
  SavePersistedState(c);
  WdfWaitLockRelease(c->Lock);
  WdfTimerStop(c->PollTimer, TRUE);
  WdfWorkItemFlush(c->PollWork);
  return STATUS_SUCCESS;
}

NTSTATUS Mtk6366BatReleaseHardware(WDFDEVICE Device, WDFCMRESLIST Translated) {
  MTK_BAT_CONTEXT *c = Mtk6366BatContext(Device);
  UNREFERENCED_PARAMETER(Translated);
#ifndef MTK_BAT_VM_TEST
  if (c->GpuRailRegistration) {
    ExUnregisterCallback(c->GpuRailRegistration);
    ZwClose(c->GpuRailHandle);
    c->GpuRailRegistration = NULL;
    c->GpuRailHandle = NULL;
  }
#endif
  WdfWaitLockAcquire(c->Lock, NULL);
  if (c->OtgLeaseActive || c->LastCharger.otg_config) {
    (void)DisableOtgBoostLocked(c);
  }
  c->Running = FALSE;
  SavePersistedState(c);
  WdfWaitLockRelease(c->Lock);
  WdfTimerStop(c->PollTimer, TRUE);
  WdfWorkItemFlush(c->PollWork);

  if (c->ClassData) {
    BatteryClassUnload(c->ClassData);
    c->ClassData = NULL;
  }
  if (c->WmiRegistered) {
    IoWMIRegistrationControl(WdfDeviceWdmGetDeviceObject(Device), WMIREG_ACTION_DEREGISTER);
    c->WmiRegistered = FALSE;
  }
  if (c->I2c6Va) {
    MmUnmapIoSpace(c->I2c6Va, MTK_BAT_MMIO_LENGTH);
    c->I2c6Va = NULL;
  }
  if (c->I2c5Va) {
    MmUnmapIoSpace(c->I2c5Va, MTK_BAT_MMIO_LENGTH);
    c->I2c5Va = NULL;
  }
  if (c->PwrapVa) {
    MmUnmapIoSpace(c->PwrapVa, MTK_BAT_MMIO_LENGTH);
    c->PwrapVa = NULL;
  }
  return STATUS_SUCCESS;
}

NTSTATUS Mtk6366BatDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit) {
  WDF_PNPPOWER_EVENT_CALLBACKS pnp;
  WDF_OBJECT_ATTRIBUTES attrs;
  WDF_IO_QUEUE_CONFIG qcfg;
  WDF_TIMER_CONFIG tcfg;
  WDF_WORKITEM_CONFIG wcfg;
  UNICODE_STRING dosLink;
  WDFDEVICE device;
  MTK_BAT_CONTEXT *c;
  NTSTATUS st;
  UNREFERENCED_PARAMETER(Driver);

  /* Allow SYSTEM & Admins full access (including charger policy writes), and
   * LOCAL SERVICE / standard users / AppContainer read-only battery status access.
   * KMDF requires DeviceName or DeviceClass when AssignSDDLString is used. */
  {
    DECLARE_CONST_UNICODE_STRING(devName, MTK_BAT_NT_DEVICE_NAME);
    DECLARE_CONST_UNICODE_STRING(sddlBattery,
        L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GR;;;WD)(A;;GR;;;RC)");
    WdfDeviceInitSetDeviceType(DeviceInit, FILE_DEVICE_BATTERY);
    WdfDeviceInitSetIoType(DeviceInit, WdfDeviceIoBuffered);
    WdfDeviceInitSetDeviceClass(DeviceInit, &gMtk6366BatClassGuid);
    st = WdfDeviceInitAssignName(DeviceInit, &devName);
    if (!NT_SUCCESS(st)) return st;
    st = WdfDeviceInitAssignSDDLString(DeviceInit, &sddlBattery);
    if (!NT_SUCCESS(st)) return st;
  }

  /* Preprocess IRP_MJ_DEVICE_CONTROL and IRP_MJ_SYSTEM_CONTROL so battc.sys
   * can complete standard IOCTL_BATTERY_* and WMI IRPs directly before KMDF. */
  st = WdfDeviceInitAssignWdmIrpPreprocessCallback(
      DeviceInit, Mtk6366BatWdmDeviceControl, IRP_MJ_DEVICE_CONTROL, NULL, 0);
  if (!NT_SUCCESS(st)) return st;
  st = WdfDeviceInitAssignWdmIrpPreprocessCallback(
      DeviceInit, Mtk6366BatWdmSystemControl, IRP_MJ_SYSTEM_CONTROL, NULL, 0);
  if (!NT_SUCCESS(st)) return st;

  WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
  pnp.EvtDevicePrepareHardware = Mtk6366BatPrepareHardware;
  pnp.EvtDeviceReleaseHardware = Mtk6366BatReleaseHardware;
  pnp.EvtDeviceD0Entry = Mtk6366BatD0Entry;
  pnp.EvtDeviceD0Exit = Mtk6366BatD0Exit;
  WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

  WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, MTK_BAT_CONTEXT);
  attrs.ExecutionLevel = WdfExecutionLevelPassive;
  st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
  if (!NT_SUCCESS(st)) return st;

  c = Mtk6366BatContext(device);
  c->Device = device;

  WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
  attrs.ParentObject = device;
  st = WdfWaitLockCreate(&attrs, &c->Lock);
  if (!NT_SUCCESS(st)) return st;

  WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
  attrs.ParentObject = device;
  WDF_WORKITEM_CONFIG_INIT(&wcfg, Mtk6366BatPollWorker);
  wcfg.AutomaticSerialization = FALSE;
  st = WdfWorkItemCreate(&wcfg, &attrs, &c->PollWork);
  if (!NT_SUCCESS(st)) return st;

  WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
  attrs.ParentObject = device;
  attrs.ExecutionLevel = WdfExecutionLevelDispatch;
  WDF_TIMER_CONFIG_INIT_PERIODIC(&tcfg, Mtk6366BatPollTimer, MTK_BAT_POLL_INTERVAL_MS);
  tcfg.AutomaticSerialization = FALSE;
  st = WdfTimerCreate(&tcfg, &attrs, &c->PollTimer);
  if (!NT_SUCCESS(st)) return st;

  WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qcfg, WdfIoQueueDispatchSequential);
  qcfg.EvtIoDeviceControl = Mtk6366BatIoDeviceControl;
  st = WdfIoQueueCreate(device, &qcfg, WDF_NO_OBJECT_ATTRIBUTES, NULL);
  if (!NT_SUCCESS(st)) return st;

  RtlInitUnicodeString(&dosLink, MTK_BAT_DOS_DEVICE_NAME);
  st = WdfDeviceCreateSymbolicLink(device, &dosLink);
  if (!NT_SUCCESS(st)) return st;
  return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath) {
  WDF_DRIVER_CONFIG config;
  if (gMtk6366BatRelocAnchor != (PVOID)DriverEntry) return STATUS_IMAGE_CHECKSUM_MISMATCH;
  WDF_DRIVER_CONFIG_INIT(&config, Mtk6366BatDeviceAdd);
  return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
