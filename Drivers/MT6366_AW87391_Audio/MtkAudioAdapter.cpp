/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 Audio Adapter Hardware & Stream Coordinator.
 */
#include "MtkAudioAdapter.h"

CMtkAw87391AudioAdapter *gMtkAw87391AudioAdapter = NULL;
KSPIN_LOCK gMtkAw87391AudioGlobalLock;

/* ==================== Non-executable Pool Operators ==================== */

PVOID __cdecl operator new(size_t size, POOL_TYPE poolType) {
  POOL_TYPE safePool = (poolType == NonPagedPool) ? NonPagedPoolNx : poolType;
  PVOID p = ExAllocatePool2(safePool == PagedPool ? POOL_FLAG_PAGED : POOL_FLAG_NON_PAGED,
                            size ? size : 1, MTK_AUDIO_POOL_TAG);
  return p;
}

PVOID __cdecl operator new(size_t size, POOL_TYPE poolType, ULONG tag) {
  POOL_TYPE safePool = (poolType == NonPagedPool) ? NonPagedPoolNx : poolType;
  PVOID p = ExAllocatePool2(safePool == PagedPool ? POOL_FLAG_PAGED : POOL_FLAG_NON_PAGED,
                            size ? size : 1, tag);
  return p;
}

VOID __cdecl operator delete(PVOID ptr, ULONG tag) {
  if (ptr) ExFreePoolWithTag(ptr, tag);
}

VOID __cdecl operator delete(PVOID ptr, size_t size) {
  UNREFERENCED_PARAMETER(size);
  if (ptr) ExFreePool(ptr);
}

/* ==================== C Bridge Callbacks for AudioCore ==================== */

static uint32_t AdapterRead32(void *ctx, MTK_AUDIO_REGION r, uint32_t off) {
  return ((CMtkAw87391AudioAdapter *)ctx)->MmioRead32(r, off);
}
static void AdapterWrite32(void *ctx, MTK_AUDIO_REGION r, uint32_t off, uint32_t v) {
  ((CMtkAw87391AudioAdapter *)ctx)->MmioWrite32(r, off, v);
}
static uint16_t AdapterRead16(void *ctx, MTK_AUDIO_REGION r, uint32_t off) {
  return ((CMtkAw87391AudioAdapter *)ctx)->MmioRead16(r, off);
}
static void AdapterWrite16(void *ctx, MTK_AUDIO_REGION r, uint32_t off, uint16_t v) {
  ((CMtkAw87391AudioAdapter *)ctx)->MmioWrite16(r, off, v);
}
static uint8_t AdapterRead8(void *ctx, MTK_AUDIO_REGION r, uint32_t off) {
  return ((CMtkAw87391AudioAdapter *)ctx)->MmioRead8(r, off);
}
static void AdapterWrite8(void *ctx, MTK_AUDIO_REGION r, uint32_t off, uint8_t v) {
  ((CMtkAw87391AudioAdapter *)ctx)->MmioWrite8(r, off, v);
}
static int AdapterPmicRead16(void *ctx, uint16_t reg, uint16_t *out) {
  return ((CMtkAw87391AudioAdapter *)ctx)->PmicRead16(reg, out);
}
static int AdapterPmicWrite16(void *ctx, uint16_t reg, uint16_t val) {
  return ((CMtkAw87391AudioAdapter *)ctx)->PmicWrite16(reg, val);
}
static void AdapterDelayUs(void *ctx, uint32_t us) {
  ((CMtkAw87391AudioAdapter *)ctx)->DelayUs(us);
}

static BOOLEAN MtkAw87391AudioIsrRoutine(_In_ PKINTERRUPT Interrupt, _In_ PVOID ServiceContext) {
  UNREFERENCED_PARAMETER(Interrupt);
  return ((CMtkAw87391AudioAdapter *)ServiceContext)->OnInterrupt();
}

static VOID MtkAw87391AudioDpcRoutine(_In_ PKDPC Dpc, _In_opt_ PVOID DeferredContext,
                               _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2) {
  UNREFERENCED_PARAMETER(Dpc);
  UNREFERENCED_PARAMETER(SystemArgument1);
  UNREFERENCED_PARAMETER(SystemArgument2);
  if (DeferredContext) {
    ((CMtkAw87391AudioAdapter *)DeferredContext)->OnIrqDpc();
  }
}

/* ==================== Board Verification (FACP EDK2/MT6789) ==================== */

static BOOLEAN VerifyMT6789Board() {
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
}

/* ==================== CMtkAw87391AudioAdapter Implementation ==================== */

CMtkAw87391AudioAdapter::CMtkAw87391AudioAdapter(PUNKNOWN UnknownOuter)
    : CUnknown(UnknownOuter),
      m_DeviceObject(NULL),
      m_Started(FALSE),
      m_PowerState(PowerDeviceD0),
      m_AudioClocksActive(0),
      m_AfeVa(NULL),
      m_SramVa(NULL),
      m_TopckgenVa(NULL),
      m_ApmixedVa{},
      m_I2c6Va(NULL),
      m_ImpcVa(NULL),
      m_Interrupt(NULL),
      m_BatFile(NULL),
      m_BatDev(NULL),
      m_WaveBufVa(NULL),
      m_WaveBufBytes(0),
      m_NotifCount(0),
      m_SampleRate(48000),
      m_PeriodFrames(240),
      m_StreamAttached(FALSE),
      m_StreamRunning(FALSE),
      m_SineGenActive(FALSE),
      m_LastHwPos(0),
      m_LastNotifChunk(0),
      m_TotalPlayBytes(0),
      m_IrqCount(0),
      m_DpcCount(0),
      m_NotifFiredCount(0),
      m_CapWaveBufVa(NULL),
      m_CapWaveBufBytes(0),
      m_CapNotifCount(0),
      m_CapSampleRate(48000),
      m_CapPeriodFrames(160),
      m_CapStreamAttached(FALSE),
      m_CapStreamRunning(FALSE),
      m_CapLastHwPos(0),
      m_CapLastNotifChunk(0),
      m_TotalCapBytes(0),
      m_UlIrqCount(0),
      m_CapNotifFiredCount(0),
      m_VolumeDbFixed(0),
      m_GainQ15(32768),
      m_Muted(0),
      m_MicVolumeDbFixed(0),
      m_MicGainQ15(65536),
      m_MicMuted(0),
      m_MicPgaGainIdx(MT6366_MIC_PGA_GAIN_24DB) {
  KeInitializeMutex(&m_HwMutex, 0);
  KeInitializeSpinLock(&m_StreamLock);
  KeInitializeDpc(&m_IrqDpc, MtkAw87391AudioDpcRoutine, this);
  RtlZeroMemory(m_NotifEvents, sizeof(m_NotifEvents));
  RtlZeroMemory(m_CapNotifEvents, sizeof(m_CapNotifEvents));
  RtlZeroMemory(&m_Ops, sizeof(m_Ops));
  m_Ops.ctx = this;
  m_Ops.mmio_read32 = AdapterRead32;
  m_Ops.mmio_write32 = AdapterWrite32;
  m_Ops.mmio_read16 = AdapterRead16;
  m_Ops.mmio_write16 = AdapterWrite16;
  m_Ops.mmio_read8 = AdapterRead8;
  m_Ops.mmio_write8 = AdapterWrite8;
  m_Ops.pmic_read16 = AdapterPmicRead16;
  m_Ops.pmic_write16 = AdapterPmicWrite16;
  m_Ops.delay_us = AdapterDelayUs;
  MtkAw87391AudioStateInit(&m_State, 0u); /* Windows: SCPSYS/INFRA/GPIO pre-initialized by UEFI */
}

CMtkAw87391AudioAdapter::~CMtkAw87391AudioAdapter() {
  StopHardware();
}

STDMETHODIMP_(NTSTATUS) CMtkAw87391AudioAdapter::NonDelegatingQueryInterface(
    _In_ REFIID Interface, _COM_Outptr_ PVOID *Object) {
  if (!Object) return STATUS_INVALID_PARAMETER;
  *Object = NULL;
  if (IsEqualGUIDAligned(Interface, IID_IUnknown)) {
    *Object = PVOID(PUNKNOWN(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IAdapterPowerManagement)) {
    *Object = PVOID(PADAPTERPOWERMANAGEMENT(this));
  } else {
    return STATUS_INVALID_PARAMETER;
  }
  PUNKNOWN(*Object)->AddRef();
  return STATUS_SUCCESS;
}

/* ==================== MMIO & Battery PWRAP Proxy ==================== */

PUCHAR CMtkAw87391AudioAdapter::RegisterVa(MTK_AUDIO_REGION r, ULONG offset, ULONG width) const {
  if (r == MTK_AUD_REG_APMIXED) {
    for (ULONG i = 0; i < PllWindowCount; ++i) {
      const auto window = PllWindows[i];
      if (m_ApmixedVa[i] && offset >= window.Offset && width <= window.Length &&
          offset - window.Offset <= window.Length - width) {
        return m_ApmixedVa[i] + (offset - window.Offset);
      }
    }
    return NULL;
  }

  PUCHAR base;
  ULONG length = MTK_AUD_PAGE_SIZE;
  switch (r) {
    case MTK_AUD_REG_AFE:      base = m_AfeVa; length = MTK_AUD_AFE_SIZE; break;
    case MTK_AUD_REG_SRAM:     base = m_SramVa; length = MTK_AUD_SRAM_SIZE; break;
    case MTK_AUD_REG_TOPCKGEN: base = m_TopckgenVa; break;
    case MTK_AUD_REG_I2C6:     base = m_I2c6Va; break;
    case MTK_AUD_REG_IMPC:     base = m_ImpcVa; break;
    default: return NULL;
  }
  return base && width <= length && offset <= length - width ? base + offset : NULL;
}

uint32_t CMtkAw87391AudioAdapter::MmioRead32(MTK_AUDIO_REGION r, uint32_t off) {
  PUCHAR va = RegisterVa(r, off, sizeof(ULONG));
  return va ? READ_REGISTER_ULONG((volatile ULONG *)va) : 0xFFFFFFFFu;
}

void CMtkAw87391AudioAdapter::MmioWrite32(MTK_AUDIO_REGION r, uint32_t off, uint32_t val) {
  PUCHAR va = RegisterVa(r, off, sizeof(ULONG));
  if (va) WRITE_REGISTER_ULONG((volatile ULONG *)va, val);
}

uint16_t CMtkAw87391AudioAdapter::MmioRead16(MTK_AUDIO_REGION r, uint32_t off) {
  PUCHAR va = RegisterVa(r, off, sizeof(USHORT));
  return va ? READ_REGISTER_USHORT((volatile USHORT *)va) : 0xFFFFu;
}

void CMtkAw87391AudioAdapter::MmioWrite16(MTK_AUDIO_REGION r, uint32_t off, uint16_t val) {
  PUCHAR va = RegisterVa(r, off, sizeof(USHORT));
  if (va) WRITE_REGISTER_USHORT((volatile USHORT *)va, val);
}

uint8_t CMtkAw87391AudioAdapter::MmioRead8(MTK_AUDIO_REGION r, uint32_t off) {
  PUCHAR va = RegisterVa(r, off, sizeof(UCHAR));
  return va ? READ_REGISTER_UCHAR((volatile UCHAR *)va) : 0xFFu;
}

void CMtkAw87391AudioAdapter::MmioWrite8(MTK_AUDIO_REGION r, uint32_t off, uint8_t val) {
  PUCHAR va = RegisterVa(r, off, sizeof(UCHAR));
  if (va) WRITE_REGISTER_UCHAR((volatile UCHAR *)va, val);
}

void CMtkAw87391AudioAdapter::DelayUs(uint32_t us) {
  if (us == 0u) return;
  if (us >= 500u && KeGetCurrentIrql() == PASSIVE_LEVEL) {
    LARGE_INTEGER dt;
    dt.QuadPart = -((LONGLONG)us * 10LL);
    KeDelayExecutionThread(KernelMode, FALSE, &dt);
  } else {
    KeStallExecutionProcessor(us);
  }
}

BOOLEAN CMtkAw87391AudioAdapter::ConnectBatteryProxyLocked() {
  UNICODE_STRING devName;
  NTSTATUS st;
  if (m_BatDev != NULL && m_BatFile != NULL) return TRUE;
  if (KeGetCurrentIrql() != PASSIVE_LEVEL) return FALSE;

  RtlInitUnicodeString(&devName, MTK_BAT_DOS_DEVICE_NAME);
  st = IoGetDeviceObjectPointer(&devName, FILE_READ_DATA | FILE_WRITE_DATA,
                                &m_BatFile, &m_BatDev);
  if (!NT_SUCCESS(st)) {
    m_BatFile = NULL;
    m_BatDev = NULL;
    return FALSE;
  }
  return TRUE;
}

VOID CMtkAw87391AudioAdapter::DisconnectBatteryProxyLocked() {
  if (m_BatFile) {
    ObDereferenceObject(m_BatFile);
    m_BatFile = NULL;
  }
  m_BatDev = NULL;
}

static NTSTATUS NTAPI AudioPmicBoundedIoctlComplete(
  PDEVICE_OBJECT DeviceObject,
  PIRP Irp,
  PVOID Context)
{
  UNREFERENCED_PARAMETER(DeviceObject);
  UNREFERENCED_PARAMETER(Irp);
  KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
  return STATUS_MORE_PROCESSING_REQUIRED;
}

int CMtkAw87391AudioAdapter::PmicIoctlLocked(uint16_t reg, uint16_t inVal, uint8_t isWrite, uint16_t *outVal) {
  MTK_BAT_AUDIO_PWRAP_REQ req;
  MTK_BAT_AUDIO_PWRAP_RESP resp;
  KEVENT ev;
  PIRP irp;
  PIO_STACK_LOCATION sp;
  PVOID sysBuf;
  ULONG bufLen = (sizeof(req) > sizeof(resp)) ? (ULONG)sizeof(req) : (ULONG)sizeof(resp);
  LARGE_INTEGER timeout;
  NTSTATUS st;

  if (KeGetCurrentIrql() != PASSIVE_LEVEL) return 0;
  if (!ConnectBatteryProxyLocked()) return 0;
  if (!m_BatDev || m_BatDev->StackSize <= 0) return 0;

  RtlZeroMemory(&req, sizeof(req));
  RtlZeroMemory(&resp, sizeof(resp));
  req.Reg = reg;
  req.Value = inVal;
  req.IsWrite = isWrite;

  irp = IoAllocateIrp(m_BatDev->StackSize, FALSE);
  if (!irp) return 0;

  sysBuf = ExAllocatePool2(POOL_FLAG_NON_PAGED, bufLen, 'A36P');
  if (!sysBuf) {
    IoFreeIrp(irp);
    return 0;
  }
  RtlCopyMemory(sysBuf, &req, sizeof(req));

  KeInitializeEvent(&ev, NotificationEvent, FALSE);

  irp->AssociatedIrp.SystemBuffer = sysBuf;
  irp->RequestorMode = KernelMode;
  irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
  irp->IoStatus.Information = 0;

  sp = IoGetNextIrpStackLocation(irp);
  sp->MajorFunction = IRP_MJ_DEVICE_CONTROL;
  sp->MinorFunction = 0;
  sp->FileObject = m_BatFile;
  sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_MTK_BAT_AUDIO_PWRAP_RW;
  sp->Parameters.DeviceIoControl.InputBufferLength = sizeof(req);
  sp->Parameters.DeviceIoControl.OutputBufferLength = sizeof(resp);
  sp->Parameters.DeviceIoControl.Type3InputBuffer = NULL;

  IoSetCompletionRoutine(irp, AudioPmicBoundedIoctlComplete, &ev, TRUE, TRUE, TRUE);

  st = IoCallDriver(m_BatDev, irp);
  if (st == STATUS_PENDING) {
    timeout.QuadPart = -(LONGLONG)250UL * 10000LL;
    st = KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, &timeout);
    if (st == STATUS_TIMEOUT) {
      (VOID)IoCancelIrp(irp);
      (VOID)KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
      st = NT_SUCCESS(irp->IoStatus.Status) ? irp->IoStatus.Status : STATUS_IO_TIMEOUT;
    } else {
      st = irp->IoStatus.Status;
    }
  } else {
    st = irp->IoStatus.Status;
  }

  if (NT_SUCCESS(st)) {
    ULONG copyLen = (irp->IoStatus.Information > 0 && irp->IoStatus.Information < sizeof(resp))
                      ? (ULONG)irp->IoStatus.Information
                      : (ULONG)sizeof(resp);
    RtlCopyMemory(&resp, sysBuf, copyLen);
  }

  IoFreeIrp(irp);
  ExFreePoolWithTag(sysBuf, 'A36P');

  if (!NT_SUCCESS(st) || resp.StatusOk == 0u) {
    if (st == STATUS_DEVICE_REMOVED || st == STATUS_NO_SUCH_DEVICE) {
      DisconnectBatteryProxyLocked();
    }
    return 0;
  }
  if (outVal) *outVal = resp.Value;
  return 1;
}

int CMtkAw87391AudioAdapter::PmicRead16(uint16_t reg, uint16_t *out) {
  return PmicIoctlLocked(reg, 0u, 0u, out);
}

int CMtkAw87391AudioAdapter::PmicWrite16(uint16_t reg, uint16_t val) {
  return PmicIoctlLocked(reg, val, 1u, NULL);
}

/* ==================== StartHardware / StopHardware ==================== */

NTSTATUS CMtkAw87391AudioAdapter::StartHardware(_In_ PDEVICE_OBJECT DeviceObject,
                                         _In_ PRESOURCELIST ResourceList) {
  ULONG memCount, irqCount, i;
  PHYSICAL_ADDRESS afePa = {}, sramPa = {}, topPa = {}, i2c6Pa = {}, impcPa = {};
  PHYSICAL_ADDRESS pllPa[PllWindowCount] = {};
  BOOLEAN haveAfe = FALSE, haveSram = FALSE, haveTop = FALSE, haveI2c6 = FALSE, haveImpc = FALSE;
  BOOLEAN haveLegacyPllAperture = FALSE;
  PCM_PARTIAL_RESOURCE_DESCRIPTOR irqDesc = NULL;
  NTSTATUS st;

  if (!VerifyMT6789Board()) return STATUS_NOT_SUPPORTED;
  if (!ResourceList) return STATUS_DEVICE_CONFIGURATION_ERROR;

  m_DeviceObject = DeviceObject;

  memCount = ResourceList->NumberOfEntriesOfType(CmResourceTypeMemory);
  for (i = 0; i < memCount; ++i) {
    PCM_PARTIAL_RESOURCE_DESCRIPTOR d = ResourceList->FindTranslatedEntry(CmResourceTypeMemory, i);
    if (!d) continue;
    ULONGLONG start = (ULONGLONG)d->u.Memory.Start.QuadPart;
    ULONG len = d->u.Memory.Length;
    if (start == MTK_AUD_PA_AFE && len == MTK_AUD_AFE_SIZE && !haveAfe) {
      afePa = d->u.Memory.Start; haveAfe = TRUE;
    } else if (start == MTK_AUD_PA_SRAM && len == MTK_AUD_SRAM_SIZE && !haveSram) {
      sramPa = d->u.Memory.Start; haveSram = TRUE;
    } else if (start == MTK_AUD_PA_TOPCKGEN && len == MTK_AUD_PAGE_SIZE && !haveTop) {
      topPa = d->u.Memory.Start; haveTop = TRUE;
    } else if (start == MTK_AUD_PA_I2C6 && len == MTK_AUD_PAGE_SIZE && !haveI2c6) {
      i2c6Pa = d->u.Memory.Start; haveI2c6 = TRUE;
    } else if (start == MTK_AUD_PA_IMP_IIC_WRAP_C && len == MTK_AUD_PAGE_SIZE && !haveImpc) {
      impcPa = d->u.Memory.Start; haveImpc = TRUE;
    } else {
      if (d->Flags & (CM_RESOURCE_MEMORY_READ_ONLY | CM_RESOURCE_MEMORY_WRITE_ONLY)) {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
      }
      if (start == MTK_AUD_PA_APMIXEDSYS && len == MTK_AUD_PAGE_SIZE && !haveLegacyPllAperture) {
        haveLegacyPllAperture = TRUE;
        continue;
      }
      ULONG window = 0;
      for (; window < PllWindowCount; ++window) {
        if (start == MTK_AUD_PA_APMIXEDSYS + PllWindows[window].Offset && len == PllWindows[window].Length) break;
      }
      if (window == PllWindowCount || pllPa[window].QuadPart != 0) {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
      }
      pllPa[window] = d->u.Memory.Start;
    }
  }
  if (!haveAfe || !haveSram || !haveTop || !haveI2c6 || !haveImpc) {
    return STATUS_DEVICE_CONFIGURATION_ERROR;
  }
  for (i = 0; i < PllWindowCount; ++i) {
    if (haveLegacyPllAperture) {
      if (pllPa[i].QuadPart != 0) return STATUS_DEVICE_CONFIGURATION_ERROR;
      pllPa[i].QuadPart = MTK_AUD_PA_APMIXEDSYS + PllWindows[i].Offset;
    } else if (pllPa[i].QuadPart == 0) {
      return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
  }

  irqCount = ResourceList->NumberOfEntriesOfType(CmResourceTypeInterrupt);
  if (irqCount < 1) return STATUS_DEVICE_CONFIGURATION_ERROR;
  irqDesc = ResourceList->FindTranslatedEntry(CmResourceTypeInterrupt, 0);
  if (!irqDesc) return STATUS_DEVICE_CONFIGURATION_ERROR;

  m_AfeVa      = (PUCHAR)MmMapIoSpaceEx(afePa,  MTK_AUD_AFE_SIZE,  PAGE_READWRITE | PAGE_NOCACHE);
  m_SramVa     = (PUCHAR)MmMapIoSpaceEx(sramPa, MTK_AUD_SRAM_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
  m_TopckgenVa = (PUCHAR)MmMapIoSpaceEx(topPa,  MTK_AUD_PAGE_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
  m_I2c6Va     = (PUCHAR)MmMapIoSpaceEx(i2c6Pa, MTK_AUD_PAGE_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
  m_ImpcVa     = (PUCHAR)MmMapIoSpaceEx(impcPa, MTK_AUD_PAGE_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
  if (!m_AfeVa || !m_SramVa || !m_TopckgenVa || !m_I2c6Va || !m_ImpcVa) {
    StopHardware();
    return STATUS_INSUFFICIENT_RESOURCES;
  }
  for (i = 0; i < PllWindowCount; ++i) {
    m_ApmixedVa[i] = (PUCHAR)MmMapIoSpaceEx(pllPa[i], PllWindows[i].Length, PAGE_READWRITE | PAGE_NOCACHE);
    if (!m_ApmixedVa[i]) {
      StopHardware();
      return STATUS_INSUFFICIENT_RESOURCES;
    }
  }

  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);

  /* Bring up 48 kHz APLL2 + TOPCKGEN + IMP_IIC_WRAP_C I2C6 + AFE core + probe AW87559 */
  (void)MtkAw87391AudioClocksInit(&m_Ops, &m_State, 48000u);
  InterlockedExchange(&m_AudioClocksActive, 1);
  (void)MtkAw87391AudioAfeInitCore(&m_Ops, &m_State);
  MtkAw87391AudioSramZero(&m_Ops, 0u, MTK_AUD_SRAM_SIZE);
  (void)MtkAw87391AudioAmpsProbe(&m_Ops, &m_State);
  (void)MtkAw87391AudioAmpsDisable(&m_Ops, &m_State);
  (void)ConnectBatteryProxyLocked(); /* Non-fatal if Mtk6366Battery starts slightly later */

  KeReleaseMutex(&m_HwMutex, FALSE);

  /* Connect AFE_IRQ_MCU (GIC INTID 266) */
  st = IoConnectInterrupt(&m_Interrupt,
                          MtkAw87391AudioIsrRoutine,
                          this,
                          NULL,
                          irqDesc->u.Interrupt.Vector,
                          (KIRQL)irqDesc->u.Interrupt.Level,
                          (KIRQL)irqDesc->u.Interrupt.Level,
                          (irqDesc->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive,
                          (irqDesc->ShareDisposition == CmResourceShareShared) ? TRUE : FALSE,
                          irqDesc->u.Interrupt.Affinity,
                          FALSE);
  if (!NT_SUCCESS(st)) {
    StopHardware();
    return st;
  }

  m_Started = TRUE;
  m_PowerState = PowerDeviceD0;

  {
    KIRQL oldIrql;
    KeAcquireSpinLock(&gMtkAw87391AudioGlobalLock, &oldIrql);
    gMtkAw87391AudioAdapter = this;
    KeReleaseSpinLock(&gMtkAw87391AudioGlobalLock, oldIrql);
  }
  return STATUS_SUCCESS;
}

VOID CMtkAw87391AudioAdapter::StopHardware() {
  {
    KIRQL oldIrql;
    KeAcquireSpinLock(&gMtkAw87391AudioGlobalLock, &oldIrql);
    if (gMtkAw87391AudioAdapter == this) gMtkAw87391AudioAdapter = NULL;
    KeReleaseSpinLock(&gMtkAw87391AudioGlobalLock, oldIrql);
  }

  if (m_Started) {
    (void)SetStreamRunning(FALSE);
    (void)SetCaptureStreamRunning(FALSE);
    m_Started = FALSE;
  }

  if (m_Interrupt) {
    IoDisconnectInterrupt(m_Interrupt);
    m_Interrupt = NULL;
  }
  KeFlushQueuedDpcs();

  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
  if (m_AfeVa && InterlockedCompareExchange(&m_AudioClocksActive, 0, 0) != 0) {
    (void)MtkAw87391AudioAfeSineGenSet(&m_Ops, &m_State, 0u);
    (void)MtkAw87391AudioAfeStopDl1(&m_Ops, &m_State);
    (void)MtkAw87391AudioAfeStopVul12(&m_Ops, &m_State);
  }
  if (m_I2c6Va && m_State.amps_enabled) {
    (void)MtkAw87391AudioAmpsDisable(&m_Ops, &m_State);
  }
  if (m_State.mic_codec_enabled) {
    (void)MtkAw87391AudioCodecDisableMic(&m_Ops, &m_State);
  }
  if (m_State.codec_enabled) {
    (void)MtkAw87391AudioCodecDisableDualSpk(&m_Ops, &m_State);
  }
  if (m_AfeVa && m_TopckgenVa && m_ApmixedVa[PllRegisters] &&
      InterlockedExchange(&m_AudioClocksActive, 0) != 0) {
    (void)MtkAw87391AudioClocksDisable(&m_Ops, &m_State);
  }
  DisconnectBatteryProxyLocked();
  KeReleaseMutex(&m_HwMutex, FALSE);

  if (m_ImpcVa)     { MmUnmapIoSpace(m_ImpcVa,     MTK_AUD_PAGE_SIZE); m_ImpcVa = NULL; }
  if (m_I2c6Va)     { MmUnmapIoSpace(m_I2c6Va,     MTK_AUD_PAGE_SIZE); m_I2c6Va = NULL; }
  for (ULONG i = 0; i < PllWindowCount; ++i) {
    if (m_ApmixedVa[i]) {
      MmUnmapIoSpace(m_ApmixedVa[i], PllWindows[i].Length);
      m_ApmixedVa[i] = NULL;
    }
  }
  if (m_TopckgenVa) { MmUnmapIoSpace(m_TopckgenVa, MTK_AUD_PAGE_SIZE); m_TopckgenVa = NULL; }
  if (m_SramVa)     { MmUnmapIoSpace(m_SramVa,     MTK_AUD_SRAM_SIZE); m_SramVa = NULL; }
  if (m_AfeVa)      { MmUnmapIoSpace(m_AfeVa,      MTK_AUD_AFE_SIZE);  m_AfeVa = NULL; }
}

/* ==================== IAdapterPowerManagement ==================== */

STDMETHODIMP_(void) CMtkAw87391AudioAdapter::PowerChangeState(_In_ POWER_STATE NewState) {
  DEVICE_POWER_STATE target = NewState.DeviceState;
  if (target == m_PowerState) return;
  if (target != PowerDeviceD0) {
    (void)SetStreamRunning(FALSE);
    (void)SetCaptureStreamRunning(FALSE);
    KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
    if (!m_SineGenActive && !m_State.afe_running && !m_State.afe_ul_running &&
        m_AfeVa && m_TopckgenVa && m_ApmixedVa[PllRegisters]) {
      InterlockedExchange(&m_AudioClocksActive, 0);
      (void)MtkAw87391AudioClocksDisable(&m_Ops, &m_State);
    }
    KeReleaseMutex(&m_HwMutex, FALSE);
    m_PowerState = target;
  } else {
    KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
    (void)MtkAw87391AudioClocksInit(&m_Ops, &m_State, m_SampleRate);
    InterlockedExchange(&m_AudioClocksActive, 1);
    (void)MtkAw87391AudioAfeInitCore(&m_Ops, &m_State);
    KeReleaseMutex(&m_HwMutex, FALSE);
    m_PowerState = PowerDeviceD0;
  }
}

STDMETHODIMP_(NTSTATUS) CMtkAw87391AudioAdapter::QueryPowerChangeState(_In_ POWER_STATE NewStateQuery) {
  UNREFERENCED_PARAMETER(NewStateQuery);
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMtkAw87391AudioAdapter::QueryDeviceCapabilities(
    _Inout_updates_bytes_(sizeof(DEVICE_CAPABILITIES)) PDEVICE_CAPABILITIES PowerDeviceCaps) {
  UNREFERENCED_PARAMETER(PowerDeviceCaps);
  return STATUS_SUCCESS;
}

/* ==================== Stream Control & DPC SRAM Feeder ==================== */

NTSTATUS CMtkAw87391AudioAdapter::AttachStream(_In_ PUCHAR WaveBufVa, _In_ ULONG BufBytes,
                                        _In_ ULONG NotifCount, _In_ ULONG SampleRate) {
  KIRQL oldIrql;
  if (!WaveBufVa || BufBytes < 256u || BufBytes > MTK_AUD_DL_SRAM_MAX || (BufBytes & 63u) != 0u) {
    return STATUS_INVALID_PARAMETER;
  }
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  if (m_StreamAttached) {
    KeReleaseSpinLock(&m_StreamLock, oldIrql);
    return STATUS_DEVICE_BUSY;
  }
  m_WaveBufVa = WaveBufVa;
  m_WaveBufBytes = BufBytes;
  m_NotifCount = NotifCount;
  m_SampleRate = SampleRate ? SampleRate : 48000u;
  m_StreamAttached = TRUE;
  m_StreamRunning = FALSE;
  m_LastHwPos = 0;
  m_LastNotifChunk = 0;
  m_TotalPlayBytes = 0;
  RtlZeroMemory(m_NotifEvents, sizeof(m_NotifEvents));
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
  return STATUS_SUCCESS;
}

VOID CMtkAw87391AudioAdapter::DetachStream() {
  KIRQL oldIrql;
  (void)SetStreamRunning(FALSE);
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  m_StreamAttached = FALSE;
  m_StreamRunning = FALSE;
  m_WaveBufVa = NULL;
  m_WaveBufBytes = 0;
  m_NotifCount = 0;
  RtlZeroMemory(m_NotifEvents, sizeof(m_NotifEvents));
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
}

NTSTATUS CMtkAw87391AudioAdapter::SetStreamRunning(_In_ BOOLEAN Running) {
  KIRQL oldIrql;
  ULONG bufBytes = 0, notifCount = 0, sampleRate = 48000u, hwPeriodFrames = 120u;
  PUCHAR waveBuf = NULL;

  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);

  if (Running) {
    KeAcquireSpinLock(&m_StreamLock, &oldIrql);
    if (!m_StreamAttached || !m_WaveBufVa || m_WaveBufBytes == 0) {
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      KeReleaseMutex(&m_HwMutex, FALSE);
      return STATUS_INVALID_DEVICE_STATE;
    }
    if (m_StreamRunning) {
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      KeReleaseMutex(&m_HwMutex, FALSE);
      return STATUS_SUCCESS;
    }
    bufBytes = m_WaveBufBytes;
    notifCount = m_NotifCount;
    sampleRate = m_SampleRate;
    waveBuf = m_WaveBufVa;
    KeReleaseSpinLock(&m_StreamLock, oldIrql);

    /* Ensure AFE clocks & core are active for this rate (don't reset UL if running!) */
    (void)MtkAw87391AudioClocksInit(&m_Ops, &m_State, sampleRate);
    InterlockedExchange(&m_AudioClocksActive, 1);
    if (!m_State.afe_ul_running) {
      (void)MtkAw87391AudioAfeInitCore(&m_Ops, &m_State);
    }

    /* Power up MT6366 dual-speaker codec & dual AW87559 smart PAs */
    if (!m_State.codec_enabled) {
      uint8_t initGain = m_Muted ? MT6366_DL_GAIN_MUTE : MT6366_DL_GAIN_0DB;
      (void)MtkAw87391AudioCodecEnableDualSpk(&m_Ops, &m_State, initGain);
    }
    if (!m_State.amps_enabled) {
      (void)MtkAw87391AudioAmpsEnableMusic(&m_Ops, &m_State);
    }

    /* Pre-fill entire Audio SRAM with initial WaveRT ring content (aligned 32-bit writes) */
    {
      uint16_t q15 = (uint16_t)m_GainQ15;
      uint8_t muted = (uint8_t)(m_Muted ? 1u : 0u);
      MtkAw87391AudioSramWriteRingScaled16(&m_Ops, bufBytes, 0u, (const int16_t *)waveBuf,
                                    bufBytes, q15, muted);
    }

    /* Choose HW IRQ0 cadence: 4 IRQs per WASAPI notification chunk (clamped 96..240 frames = 2..5 ms) */
    {
      ULONG totalFrames = bufBytes / 4u;
      ULONG chunks = (notifCount >= 2u) ? notifCount : 2u;
      hwPeriodFrames = totalFrames / (chunks * 4u);
      if (hwPeriodFrames < 96u) hwPeriodFrames = 96u;
      if (hwPeriodFrames > 240u) hwPeriodFrames = 240u;
    }

    KeAcquireSpinLock(&m_StreamLock, &oldIrql);
    m_PeriodFrames = hwPeriodFrames;
    m_LastHwPos = 0;
    m_LastNotifChunk = 0;
    m_StreamRunning = TRUE;
    KeReleaseSpinLock(&m_StreamLock, oldIrql);

    (void)MtkAw87391AudioAfeStartDl1Sram(&m_Ops, &m_State, sampleRate, bufBytes, hwPeriodFrames, 1u);
  } else {
    KeAcquireSpinLock(&m_StreamLock, &oldIrql);
    m_StreamRunning = FALSE;
    KeReleaseSpinLock(&m_StreamLock, oldIrql);

    if (m_AfeVa && !m_SineGenActive &&
        InterlockedCompareExchange(&m_AudioClocksActive, 0, 0) != 0) {
      (void)MtkAw87391AudioAfeStopDl1(&m_Ops, &m_State);
      MtkAw87391AudioSramZero(&m_Ops, MTK_AUD_DL_SRAM_OFFSET, MTK_AUD_DL_SRAM_MAX);
    }
    if (!m_SineGenActive) {
      if (m_State.amps_enabled) (void)MtkAw87391AudioAmpsDisable(&m_Ops, &m_State);
      if (m_State.codec_enabled) (void)MtkAw87391AudioCodecDisableDualSpk(&m_Ops, &m_State);
    }
  }

  KeReleaseMutex(&m_HwMutex, FALSE);
  return STATUS_SUCCESS;
}

NTSTATUS CMtkAw87391AudioAdapter::RegisterNotifEvent(_In_ PKEVENT Event) {
  KIRQL oldIrql;
  ULONG i;
  if (!Event) return STATUS_INVALID_PARAMETER;
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
    if (m_NotifEvents[i] == Event) {
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      return STATUS_SUCCESS;
    }
  }
  for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
    if (m_NotifEvents[i] == NULL) {
      m_NotifEvents[i] = Event;
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      return STATUS_SUCCESS;
    }
  }
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
  return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS CMtkAw87391AudioAdapter::UnregisterNotifEvent(_In_ PKEVENT Event) {
  KIRQL oldIrql;
  ULONG i;
  if (!Event) return STATUS_INVALID_PARAMETER;
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
    if (m_NotifEvents[i] == Event) {
      m_NotifEvents[i] = NULL;
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      return STATUS_SUCCESS;
    }
  }
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
  return STATUS_NOT_FOUND;
}

VOID CMtkAw87391AudioAdapter::QueryStreamPosition(_Out_ ULONGLONG *PlayOffset,
                                           _Out_ ULONGLONG *WriteOffset) {
  KIRQL oldIrql;
  ULONGLONG play = 0;
  ULONG lead = 256u;
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  if (m_StreamRunning && m_WaveBufBytes > 0 && m_AfeVa) {
    ULONG hwPos = MtkAw87391AudioAfeGetDl1PositionBytes(&m_Ops, &m_State);
    ULONG delta = (hwPos >= m_LastHwPos) ? (hwPos - m_LastHwPos)
                                         : (m_WaveBufBytes - m_LastHwPos + hwPos);
    m_LastHwPos = hwPos;
    m_TotalPlayBytes += delta;
  }
  play = m_TotalPlayBytes;
  KeReleaseSpinLock(&m_StreamLock, oldIrql);

  *PlayOffset = play;
  *WriteOffset = play + lead;
}

/* ==================== Capture Stream Control (VUL12 + MT6366 AMIC) ==================== */

VOID CMtkAw87391AudioAdapter::DrainCaptureSramLocked() {
  if (!m_CapStreamRunning || !m_CapWaveBufVa || m_CapWaveBufBytes < 256u || !m_AfeVa || !m_SramVa) {
    return;
  }
  ULONG bufBytes = m_CapWaveBufBytes;
  ULONG hwPos = MtkAw87391AudioAfeGetVul12PositionBytes(&m_Ops, &m_State);
  ULONG delta = (hwPos >= m_CapLastHwPos) ? (hwPos - m_CapLastHwPos)
                                          : (bufBytes - m_CapLastHwPos + hwPos);
  if (delta == 0u) return;

  uint32_t q15 = (uint32_t)m_MicGainQ15;
  uint8_t muted = (uint8_t)(m_MicMuted ? 1u : 0u);
  ULONG firstLen = bufBytes - m_CapLastHwPos;
  if (firstLen > delta) firstLen = delta;
  MtkAw87391AudioSramReadRingScaled16(&m_Ops, MTK_AUD_UL_SRAM_OFFSET, bufBytes, m_CapLastHwPos,
                                      (int16_t *)(m_CapWaveBufVa + m_CapLastHwPos),
                                      firstLen, q15, muted);
  if (delta > firstLen) {
    MtkAw87391AudioSramReadRingScaled16(&m_Ops, MTK_AUD_UL_SRAM_OFFSET, bufBytes, 0u,
                                        (int16_t *)m_CapWaveBufVa,
                                        delta - firstLen, q15, muted);
  }
  m_CapLastHwPos = hwPos;
  m_TotalCapBytes += delta;
}

NTSTATUS CMtkAw87391AudioAdapter::AttachCaptureStream(_In_ PUCHAR WaveBufVa, _In_ ULONG BufBytes,
                                                      _In_ ULONG NotifCount, _In_ ULONG SampleRate) {
  KIRQL oldIrql;
  if (!WaveBufVa || BufBytes < 256u || BufBytes > MTK_AUD_UL_SRAM_MAX || (BufBytes & 63u) != 0u) {
    return STATUS_INVALID_PARAMETER;
  }
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  if (m_CapStreamAttached) {
    KeReleaseSpinLock(&m_StreamLock, oldIrql);
    return STATUS_DEVICE_BUSY;
  }
  m_CapWaveBufVa = WaveBufVa;
  m_CapWaveBufBytes = BufBytes;
  m_CapNotifCount = NotifCount;
  m_CapSampleRate = SampleRate ? SampleRate : 48000u;
  m_CapStreamAttached = TRUE;
  m_CapStreamRunning = FALSE;
  m_CapLastHwPos = 0;
  m_CapLastNotifChunk = 0;
  m_TotalCapBytes = 0;
  RtlZeroMemory(m_CapNotifEvents, sizeof(m_CapNotifEvents));
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
  return STATUS_SUCCESS;
}

VOID CMtkAw87391AudioAdapter::DetachCaptureStream() {
  KIRQL oldIrql;
  (void)SetCaptureStreamRunning(FALSE);
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  m_CapStreamAttached = FALSE;
  m_CapStreamRunning = FALSE;
  m_CapWaveBufVa = NULL;
  m_CapWaveBufBytes = 0;
  m_CapNotifCount = 0;
  RtlZeroMemory(m_CapNotifEvents, sizeof(m_CapNotifEvents));
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
}

NTSTATUS CMtkAw87391AudioAdapter::SetCaptureStreamRunning(_In_ BOOLEAN Running) {
  KIRQL oldIrql;
  ULONG bufBytes = 0, notifCount = 0, sampleRate = 48000u, hwPeriodFrames = 160u;

  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);

  if (Running) {
    KeAcquireSpinLock(&m_StreamLock, &oldIrql);
    if (!m_CapStreamAttached || !m_CapWaveBufVa || m_CapWaveBufBytes == 0) {
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      KeReleaseMutex(&m_HwMutex, FALSE);
      return STATUS_INVALID_DEVICE_STATE;
    }
    if (m_CapStreamRunning) {
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      KeReleaseMutex(&m_HwMutex, FALSE);
      return STATUS_SUCCESS;
    }
    bufBytes = m_CapWaveBufBytes;
    notifCount = m_CapNotifCount;
    sampleRate = m_CapSampleRate;
    KeReleaseSpinLock(&m_StreamLock, oldIrql);

    /* Ensure AFE clocks & core are active (do NOT reset DL1 if playback is running!) */
    (void)MtkAw87391AudioClocksInit(&m_Ops, &m_State, sampleRate);
    InterlockedExchange(&m_AudioClocksActive, 1);
    if (!m_State.afe_running) {
      (void)MtkAw87391AudioAfeInitCore(&m_Ops, &m_State);
    }

    if (!m_State.mic_codec_enabled) {
      uint8_t pga = (uint8_t)m_MicPgaGainIdx;
      (void)MtkAw87391AudioCodecEnableMic(&m_Ops, &m_State, pga);
    }

    MtkAw87391AudioSramZero(&m_Ops, MTK_AUD_UL_SRAM_OFFSET, bufBytes);

    /* Choose HW IRQ1 cadence: 4 IRQs per notification chunk (clamped 96..240 frames = 2..5 ms) */
    {
      ULONG totalFrames = bufBytes / 4u;
      ULONG chunks = (notifCount >= 2u) ? notifCount : 2u;
      hwPeriodFrames = totalFrames / (chunks * 4u);
      if (hwPeriodFrames < 96u) hwPeriodFrames = 96u;
      if (hwPeriodFrames > 240u) hwPeriodFrames = 240u;
    }

    KeAcquireSpinLock(&m_StreamLock, &oldIrql);
    m_CapPeriodFrames = hwPeriodFrames;
    m_CapLastHwPos = 0;
    m_CapLastNotifChunk = 0;
    m_CapStreamRunning = TRUE;
    KeReleaseSpinLock(&m_StreamLock, oldIrql);

    (void)MtkAw87391AudioAfeStartVul12Sram(&m_Ops, &m_State, sampleRate, bufBytes, hwPeriodFrames, 1u);
  } else {
    KeAcquireSpinLock(&m_StreamLock, &oldIrql);
    m_CapStreamRunning = FALSE;
    KeReleaseSpinLock(&m_StreamLock, oldIrql);

    if (m_AfeVa && m_State.afe_ul_running &&
        InterlockedCompareExchange(&m_AudioClocksActive, 0, 0) != 0) {
      (void)MtkAw87391AudioAfeStopVul12(&m_Ops, &m_State);
      MtkAw87391AudioSramZero(&m_Ops, MTK_AUD_UL_SRAM_OFFSET, MTK_AUD_UL_SRAM_MAX);
    }
    if (m_State.mic_codec_enabled) {
      (void)MtkAw87391AudioCodecDisableMic(&m_Ops, &m_State);
    }
  }

  KeReleaseMutex(&m_HwMutex, FALSE);
  return STATUS_SUCCESS;
}

NTSTATUS CMtkAw87391AudioAdapter::RegisterCaptureNotifEvent(_In_ PKEVENT Event) {
  KIRQL oldIrql;
  ULONG i;
  if (!Event) return STATUS_INVALID_PARAMETER;
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
    if (m_CapNotifEvents[i] == Event) {
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      return STATUS_SUCCESS;
    }
  }
  for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
    if (m_CapNotifEvents[i] == NULL) {
      m_CapNotifEvents[i] = Event;
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      return STATUS_SUCCESS;
    }
  }
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
  return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS CMtkAw87391AudioAdapter::UnregisterCaptureNotifEvent(_In_ PKEVENT Event) {
  KIRQL oldIrql;
  ULONG i;
  if (!Event) return STATUS_INVALID_PARAMETER;
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
    if (m_CapNotifEvents[i] == Event) {
      m_CapNotifEvents[i] = NULL;
      KeReleaseSpinLock(&m_StreamLock, oldIrql);
      return STATUS_SUCCESS;
    }
  }
  KeReleaseSpinLock(&m_StreamLock, oldIrql);
  return STATUS_NOT_FOUND;
}

VOID CMtkAw87391AudioAdapter::QueryCaptureStreamPosition(_Out_ ULONGLONG *PlayOffset,
                                                         _Out_ ULONGLONG *WriteOffset) {
  KIRQL oldIrql;
  ULONGLONG cap = 0;
  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  DrainCaptureSramLocked();
  cap = m_TotalCapBytes;
  KeReleaseSpinLock(&m_StreamLock, oldIrql);

  *PlayOffset = cap;
  *WriteOffset = cap;
}

/* ==================== ISR & DPC ==================== */

BOOLEAN CMtkAw87391AudioAdapter::OnInterrupt() {
  if (!m_AfeVa || InterlockedCompareExchange(&m_AudioClocksActive, 0, 0) == 0) return FALSE;
  uint32_t mcu = MtkAw87391AudioAfeAckIrq0(&m_Ops, &m_State);
  if (mcu == 0u) return FALSE;
  if (mcu & MTK_AUD_AFE_IRQ0_BIT) InterlockedIncrement(&m_IrqCount);
  if (mcu & MTK_AUD_AFE_IRQ1_BIT) InterlockedIncrement(&m_UlIrqCount);
  KeInsertQueueDpc(&m_IrqDpc, NULL, NULL);
  return TRUE;
}

VOID CMtkAw87391AudioAdapter::OnIrqDpc() {
  KIRQL oldIrql;
  BOOLEAN fireNotif = FALSE;
  BOOLEAN fireCapNotif = FALSE;
  PKEVENT eventsCopy[MTK_AUD_MAX_NOTIF_EVENTS];
  PKEVENT capEventsCopy[MTK_AUD_MAX_NOTIF_EVENTS];
  ULONG i;

  InterlockedIncrement(&m_DpcCount);
  RtlZeroMemory(eventsCopy, sizeof(eventsCopy));
  RtlZeroMemory(capEventsCopy, sizeof(capEventsCopy));

  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  if (m_StreamRunning && m_WaveBufVa && m_WaveBufBytes >= 256u && m_AfeVa && m_SramVa) {
    ULONG bufBytes = m_WaveBufBytes;
    ULONG hwPos = MtkAw87391AudioAfeGetDl1PositionBytes(&m_Ops, &m_State);
    ULONG delta = (hwPos >= m_LastHwPos) ? (hwPos - m_LastHwPos)
                                         : (bufBytes - m_LastHwPos + hwPos);
    uint16_t q15 = (uint16_t)m_GainQ15;
    uint8_t muted = (uint8_t)(m_Muted ? 1u : 0u);

    m_LastHwPos = hwPos;
    m_TotalPlayBytes += delta;

    if (m_NotifCount >= 2u) {
      ULONG chunkBytes = bufBytes / m_NotifCount;
      ULONG curChunk = (chunkBytes > 0u) ? (hwPos / chunkBytes) : 0u;
      if (curChunk >= m_NotifCount) curChunk = m_NotifCount - 1u;
      ULONG offInChunk = hwPos - (curChunk * chunkBytes);

      /* Fire WaveRT NotificationEvent when hardware enters a new chunk */
      if (curChunk != m_LastNotifChunk) {
        m_LastNotifChunk = curChunk;
        fireNotif = TRUE;
        for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
          eventsCopy[i] = m_NotifEvents[i];
        }
      }

      /* Copy the NEXT chunk from cached RAM WaveRT ring into 32-bit aligned Audio SRAM. */
      if (m_NotifCount == 2u) {
        if (offInChunk >= (chunkBytes / 2u)) {
          ULONG nextHalfOff = (1u - curChunk) * chunkBytes;
          MtkAw87391AudioSramWriteRingScaled16(&m_Ops, bufBytes, nextHalfOff,
                                        (const int16_t *)(m_WaveBufVa + nextHalfOff),
                                        chunkBytes, q15, muted);
        }
      } else {
        ULONG nextChunk = (curChunk + 1u) % m_NotifCount;
        ULONG nextOff = nextChunk * chunkBytes;
        MtkAw87391AudioSramWriteRingScaled16(&m_Ops, bufBytes, nextOff,
                                      (const int16_t *)(m_WaveBufVa + nextOff),
                                      chunkBytes, q15, muted);
      }
    } else {
      ULONG lead = (bufBytes / 2u < 4096u) ? (bufBytes / 2u) : 4096u;
      ULONG startOff = ((hwPos + 128u) % bufBytes) & ~3u;
      ULONG firstLen = bufBytes - startOff;
      if (firstLen > lead) firstLen = lead;
      MtkAw87391AudioSramWriteRingScaled16(&m_Ops, bufBytes, startOff,
                                    (const int16_t *)(m_WaveBufVa + startOff),
                                    firstLen, q15, muted);
      if (lead > firstLen) {
        MtkAw87391AudioSramWriteRingScaled16(&m_Ops, bufBytes, 0u,
                                      (const int16_t *)m_WaveBufVa,
                                      lead - firstLen, q15, muted);
      }
    }
  }

  /* Service active VUL12 capture stream (SRAM 0x8000.. -> cached RAM WaveRT buffer) */
  if (m_CapStreamRunning && m_CapWaveBufVa && m_CapWaveBufBytes >= 256u && m_AfeVa && m_SramVa) {
    DrainCaptureSramLocked();
    if (m_CapNotifCount >= 2u) {
      ULONG chunkBytes = m_CapWaveBufBytes / m_CapNotifCount;
      ULONG curChunk = (chunkBytes > 0u) ? (m_CapLastHwPos / chunkBytes) : 0u;
      if (curChunk >= m_CapNotifCount) curChunk = m_CapNotifCount - 1u;
      if (curChunk != m_CapLastNotifChunk) {
        m_CapLastNotifChunk = curChunk;
        fireCapNotif = TRUE;
        for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
          capEventsCopy[i] = m_CapNotifEvents[i];
        }
      }
    }
  }
  KeReleaseSpinLock(&m_StreamLock, oldIrql);

  if (fireNotif) {
    InterlockedIncrement(&m_NotifFiredCount);
    for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
      if (eventsCopy[i]) {
        KeSetEvent(eventsCopy[i], 0, FALSE);
      }
    }
  }
  if (fireCapNotif) {
    InterlockedIncrement(&m_CapNotifFiredCount);
    for (i = 0; i < MTK_AUD_MAX_NOTIF_EVENTS; ++i) {
      if (capEventsCopy[i]) {
        KeSetEvent(capEventsCopy[i], 0, FALSE);
      }
    }
  }
}

/* ==================== Volume / Mute / Diagnostics ==================== */

VOID CMtkAw87391AudioAdapter::SetVolumeDb(_In_ int32_t DbFixed) {
  if (DbFixed > 0) DbFixed = 0;
  if (DbFixed < -(64 * 65536)) DbFixed = -(64 * 65536);
  InterlockedExchange(&m_VolumeDbFixed, DbFixed);
  InterlockedExchange(&m_GainQ15, (LONG)MtkAw87391AudioDbFixedToQ15(DbFixed));
}

VOID CMtkAw87391AudioAdapter::SetMute(_In_ BOOLEAN Muted) {
  InterlockedExchange(&m_Muted, Muted ? 1 : 0);
  if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
    KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
    (void)MtkAw87391AudioCodecSetGainAndMute(&m_Ops, &m_State, MT6366_DL_GAIN_0DB, Muted ? 1u : 0u);
    KeReleaseMutex(&m_HwMutex, FALSE);
  }
}

VOID CMtkAw87391AudioAdapter::SetMicVolumeDb(_In_ int32_t DbFixed) {
  if (DbFixed > 0) DbFixed = 0;
  if (DbFixed < -(48 * 65536)) DbFixed = -(48 * 65536);
  InterlockedExchange(&m_MicVolumeDbFixed, DbFixed);

  /* Map Windows 0..-48 dB mic slider to +30..-18 dB total capture gain:
   *   - Analog MT6366 PGA handles 0..+24 dB in 6 dB hardware steps (idx 0..4)
   *   - Digital Q15 stage supplies up to +6 dB boost (at 0 dB slider) and smooth fine trim
   *     so default Windows mic level (80-100%) records loud, clear voice without noise-floor loss. */
  int32_t effDb = DbFixed + (30 * 65536);
  uint8_t pga = 0u;
  uint32_t q15 = 32768u;
  if (effDb >= (24 * 65536)) {
    pga = MT6366_MIC_PGA_GAIN_24DB;
    /* +0..+6 dB digital boost: 65536 = +6 dB (2.0x), computed via 2.0 * 10^((boost-6)/20) */
    int32_t boostRem = effDb - (30 * 65536); /* -6..0 dB */
    q15 = (uint32_t)MtkAw87391AudioDbFixedToQ15(boostRem) * 2u;
  } else if (effDb > 0) {
    int32_t step = (effDb + (6 * 65536) - 1) / (6 * 65536);
    if (step > 4) step = 4;
    pga = (uint8_t)step;
    q15 = (uint32_t)MtkAw87391AudioDbFixedToQ15(effDb - (step * 6 * 65536));
  } else {
    pga = 0u;
    q15 = (uint32_t)MtkAw87391AudioDbFixedToQ15(effDb);
  }
  InterlockedExchange(&m_MicPgaGainIdx, (LONG)pga);
  InterlockedExchange(&m_MicGainQ15, (LONG)q15);

  if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
    KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
    (void)MtkAw87391AudioCodecSetMicGain(&m_Ops, &m_State, pga);
    KeReleaseMutex(&m_HwMutex, FALSE);
  }
}

VOID CMtkAw87391AudioAdapter::SetMicMute(_In_ BOOLEAN Muted) {
  InterlockedExchange(&m_MicMuted, Muted ? 1 : 0);
}

NTSTATUS CMtkAw87391AudioAdapter::RunMicHardwareTest(_In_ const MTK_AUD_MIC_TEST_REQ *Req,
                                                     _Out_ MTK_AUD_MIC_TEST_RESP *Resp) {
  ULONG durMs = 300u;
  uint8_t pga = MT6366_MIC_PGA_GAIN_18DB;
  ULONG testBufBytes = 8192u; /* 2048 stereo frames = 42.67 ms ring at 48 kHz */
  ULONG pmicErrBefore, irqBefore;
  ULONG elapsedMs = 0u;
  ULONG lastPos = 0u;
  int64_t sumAbsL = 0, sumAbsR = 0;
  int32_t minL = 32767, maxL = -32768, minR = 32767, maxR = -32768;
  ULONG nzL = 0u, nzR = 0u, totalFrames = 0u, firstFilled = 0u;

  if (!Resp) return STATUS_INVALID_PARAMETER;
  RtlZeroMemory(Resp, sizeof(*Resp));
  if (!m_Started || !m_AfeVa || !m_SramVa) return STATUS_DEVICE_NOT_READY;

  if (Req) {
    if (Req->DurationMs >= 50u && Req->DurationMs <= 1500u) durMs = Req->DurationMs;
    if (Req->PgaGainIdx <= MT6366_MIC_PGA_GAIN_24DB) pga = (uint8_t)Req->PgaGainIdx;
  }

  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
  if (m_CapStreamRunning) {
    KeReleaseMutex(&m_HwMutex, FALSE);
    return STATUS_DEVICE_BUSY;
  }

  pmicErrBefore = m_State.pmic_err_count;
  irqBefore = (ULONG)m_UlIrqCount;

  (void)MtkAw87391AudioClocksInit(&m_Ops, &m_State, 48000u);
  InterlockedExchange(&m_AudioClocksActive, 1);
  if (!m_State.afe_running) {
    (void)MtkAw87391AudioAfeInitCore(&m_Ops, &m_State);
  }
  MtkAw87391AudioSramZero(&m_Ops, MTK_AUD_UL_SRAM_OFFSET, testBufBytes);

  if (!MtkAw87391AudioCodecEnableMic(&m_Ops, &m_State, pga)) {
    Resp->PmicErrDelta = m_State.pmic_err_count - pmicErrBefore;
    KeReleaseMutex(&m_HwMutex, FALSE);
    return STATUS_IO_DEVICE_ERROR;
  }
  if (!MtkAw87391AudioAfeStartVul12Sram(&m_Ops, &m_State, 48000u, testBufBytes, 240u, 1u)) {
    (void)MtkAw87391AudioCodecDisableMic(&m_Ops, &m_State);
    KeReleaseMutex(&m_HwMutex, FALSE);
    return STATUS_IO_DEVICE_ERROR;
  }

  Resp->DurationMs = durMs;
  Resp->PgaGainIdx = pga;
  Resp->CurStart = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_CUR);

  /* Let analog bias + IIR settle for 40 ms before accumulating audio stats */
  DelayUs(40000u);
  lastPos = MtkAw87391AudioAfeGetVul12PositionBytes(&m_Ops, &m_State);

  /* Snapshot live hardware registers while VUL12 + MT6366 AMIC are active */
  Resp->RegAfeUlSrcCon0 = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_SRC_CON0);
  Resp->RegAfeUlDlCon0  = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_ADDA_UL_DL_CON0);
  Resp->RegAfeVul12Con0 = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_CON0);
  Resp->RegAfeAgentOn   = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON);
  Resp->RegAfeTopCon0   = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_AUDIO_TOP_CON0);
  (void)PmicRead16(MT6366_AUDENC_ANA_CON0, &Resp->RegPmicAna0);
  (void)PmicRead16(MT6366_AUDENC_ANA_CON1, &Resp->RegPmicAna1);
  (void)PmicRead16(MT6366_AUDENC_ANA_CON9, &Resp->RegPmicAna9);
  (void)PmicRead16(MT6366_AUDENC_ANA_CON12, &Resp->RegPmicAna12);
  (void)PmicRead16(MT6366_AFE_UL_SRC_CON0_L, &Resp->RegPmicUlSrc);
  (void)PmicRead16(MT6366_GPIO_MODE3, &Resp->RegPmicGpioMode3);

  while (elapsedMs < durMs) {
    DelayUs(20000u);
    elapsedMs += 20u;
    ULONG curPos = MtkAw87391AudioAfeGetVul12PositionBytes(&m_Ops, &m_State);
    ULONG delta = (curPos >= lastPos) ? (curPos - lastPos) : (testBufBytes - lastPos + curPos);
    ULONG pos = lastPos;
    ULONG frames = delta / 4u;
    for (ULONG f = 0; f < frames; ++f) {
      uint32_t w = MmioRead32(MTK_AUD_REG_SRAM, MTK_AUD_UL_SRAM_OFFSET + pos);
      int16_t l = (int16_t)(w & 0xFFFFu);
      int16_t r = (int16_t)((w >> 16) & 0xFFFFu);
      if (firstFilled < 8u) {
        Resp->FirstSamples[firstFilled * 2u] = l;
        Resp->FirstSamples[firstFilled * 2u + 1u] = r;
        firstFilled++;
      }
      if (l < minL) minL = l;
      if (l > maxL) maxL = l;
      if (r < minR) minR = r;
      if (r > maxR) maxR = r;
      sumAbsL += (l < 0) ? -(int64_t)l : (int64_t)l;
      sumAbsR += (r < 0) ? -(int64_t)r : (int64_t)r;
      if (l != 0) nzL++;
      if (r != 0) nzR++;
      totalFrames++;
      pos += 4u;
      if (pos >= testBufBytes) pos = 0u;
    }
    lastPos = curPos;
  }

  Resp->CurEnd = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_CUR);
  Resp->CurMoved = (Resp->CurEnd != Resp->CurStart) ? 1u : 0u;
  Resp->IrqDelta = (ULONG)m_UlIrqCount - irqBefore;
  Resp->PmicErrDelta = m_State.pmic_err_count - pmicErrBefore;
  Resp->FramesSampled = totalFrames;
  if (totalFrames > 0u) {
    Resp->MinL = minL;
    Resp->MaxL = maxL;
    Resp->MinR = minR;
    Resp->MaxR = maxR;
    Resp->AvgAbsL = (uint32_t)(sumAbsL / (int64_t)totalFrames);
    Resp->AvgAbsR = (uint32_t)(sumAbsR / (int64_t)totalFrames);
    Resp->NonZeroSamplesL = nzL;
    Resp->NonZeroSamplesR = nzR;
  }
  Resp->StatusOk = 1u;

  (void)MtkAw87391AudioAfeStopVul12(&m_Ops, &m_State);
  MtkAw87391AudioSramZero(&m_Ops, MTK_AUD_UL_SRAM_OFFSET, testBufBytes);
  (void)MtkAw87391AudioCodecDisableMic(&m_Ops, &m_State);

  KeReleaseMutex(&m_HwMutex, FALSE);
  return STATUS_SUCCESS;
}

NTSTATUS CMtkAw87391AudioAdapter::SetSineGen(_In_ BOOLEAN Enable) {
  if (!m_Started) return STATUS_DEVICE_NOT_READY;
  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
  if (Enable) {
    (void)MtkAw87391AudioClocksInit(&m_Ops, &m_State, 48000u);
    InterlockedExchange(&m_AudioClocksActive, 1);
    (void)MtkAw87391AudioAfeInitCore(&m_Ops, &m_State);
    if (!m_State.codec_enabled) {
      (void)MtkAw87391AudioCodecEnableDualSpk(&m_Ops, &m_State, MT6366_DL_GAIN_0DB);
    }
    if (!m_State.amps_enabled) {
      (void)MtkAw87391AudioAmpsEnableMusic(&m_Ops, &m_State);
    }
    (void)MtkAw87391AudioAfeSineGenSet(&m_Ops, &m_State, 1u);
    m_SineGenActive = TRUE;
  } else {
    if (m_AfeVa && InterlockedCompareExchange(&m_AudioClocksActive, 0, 0) != 0) {
      (void)MtkAw87391AudioAfeSineGenSet(&m_Ops, &m_State, 0u);
    }
    m_SineGenActive = FALSE;
    if (!m_StreamRunning) {
      if (m_State.amps_enabled) (void)MtkAw87391AudioAmpsDisable(&m_Ops, &m_State);
      if (m_State.codec_enabled) (void)MtkAw87391AudioCodecDisableDualSpk(&m_Ops, &m_State);
    }
  }
  KeReleaseMutex(&m_HwMutex, FALSE);
  return STATUS_SUCCESS;
}

VOID CMtkAw87391AudioAdapter::FillTelemetry(_Out_ MTK_AUD_TELEMETRY *Out) {
  KIRQL oldIrql;
  RtlZeroMemory(Out, sizeof(*Out));
  Out->Version = MTK_AUD_TELEMETRY_VERSION;
  Out->Size = sizeof(*Out);
  Out->Started = m_Started ? 1u : 0u;
  Out->PowerStateD = (uint32_t)m_PowerState;
  Out->SineGenEnabled = m_SineGenActive ? 1u : 0u;

  Out->AmpLeftPresent = m_State.amp_left_present;
  Out->AmpRightPresent = m_State.amp_right_present;
  Out->AmpLeftId = m_State.amp_left_id;
  Out->AmpRightId = m_State.amp_right_id;
  Out->CodecEnabled = m_State.codec_enabled;
  Out->AmpsEnabled = m_State.amps_enabled;
  Out->AfeRunning = m_State.afe_running;
  Out->Muted = (uint8_t)(m_Muted ? 1u : 0u);
  Out->MicCodecEnabled = m_State.mic_codec_enabled;
  Out->AfeUlRunning = m_State.afe_ul_running;
  Out->MicMuted = (uint8_t)(m_MicMuted ? 1u : 0u);
  Out->MicPgaGainIdx = (uint8_t)m_MicPgaGainIdx;
  Out->MicVolumeDbFixed = (int32_t)m_MicVolumeDbFixed;
  Out->BatteryProxyReady = (m_BatDev != NULL) ? 1u : 0u;
  Out->ZcdGainIdx = m_State.zcd_gain_idx;
  Out->GainQ15 = (uint16_t)m_GainQ15;
  Out->VolumeDbFixed = (int32_t)m_VolumeDbFixed;
  Out->PmicErrCount = m_State.pmic_err_count;
  Out->I2c6ErrCount = m_State.i2c6_err_count;
  Out->IrqCount = (uint32_t)m_IrqCount;
  Out->UlIrqCount = (uint32_t)m_UlIrqCount;
  Out->DpcCount = (uint32_t)m_DpcCount;
  Out->NotifFiredCount = (uint32_t)m_NotifFiredCount;
  Out->CapNotifFiredCount = (uint32_t)m_CapNotifFiredCount;

  KeAcquireSpinLock(&m_StreamLock, &oldIrql);
  Out->StreamActive = m_StreamAttached ? 1u : 0u;
  Out->StreamRunning = m_StreamRunning ? 1u : 0u;
  Out->SampleRate = m_SampleRate;
  Out->BufBytes = m_WaveBufBytes;
  Out->PeriodFrames = m_PeriodFrames;
  Out->NotifCount = m_NotifCount;
  Out->TotalPlayBytes = m_TotalPlayBytes;
  Out->CapStreamActive = m_CapStreamAttached ? 1u : 0u;
  Out->CapStreamRunning = m_CapStreamRunning ? 1u : 0u;
  Out->TotalCapBytes = m_TotalCapBytes;
  KeReleaseSpinLock(&m_StreamLock, oldIrql);

  if (m_AfeVa && InterlockedCompareExchange(&m_AudioClocksActive, 0, 0) != 0) {
    Out->LiveDl1PosBytes = MtkAw87391AudioAfeGetDl1PositionBytes(&m_Ops, &m_State);
    Out->LiveVul12PosBytes = MtkAw87391AudioAfeGetVul12PositionBytes(&m_Ops, &m_State);
    Out->RegAfeDacCon0 = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_DAC_CON0);
    Out->RegAfeAgentOn = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_AGENT_ON);
    Out->RegAfeDl1Cur  = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_DL1_CUR);
    Out->RegAfeVul12Cur = MmioRead32(MTK_AUD_REG_AFE, MTK_AUD_AFE_VUL12_CUR);
  }
  if (m_ApmixedVa[PllRegisters]) {
    Out->RegApll2Con0 = MmioRead32(MTK_AUD_REG_APMIXED, MTK_AUD_APMIXED_APLL2_CON0);
    Out->RegApll2Con2 = MmioRead32(MTK_AUD_REG_APMIXED, MTK_AUD_APMIXED_APLL2_CON2);
  }
}

NTSTATUS CMtkAw87391AudioAdapter::TransferAw35615I2c6(_In_ const MTK_AUD_AW35615_REQ *Req,
                                                     _Out_ MTK_AUD_AW35615_RESP *Resp) {
  int ok = 0;
  if (!Req || !Resp) return STATUS_INVALID_PARAMETER;
  RtlZeroMemory(Resp, sizeof(*Resp));
  if (Req->Len == 0u || Req->Len > MTK_AUD_AW35615_MAX_BYTES) {
    return STATUS_INVALID_PARAMETER;
  }

  KeWaitForSingleObject(&m_HwMutex, Executive, KernelMode, FALSE, NULL);
  /* Do NOT gate on m_PowerState == PowerDeviceD0: Windows PortCls automatically
   * idles audio adapters to D3 after ~10-30s of silence while leaving I2C6,
   * IMP_IIC_WRAP_C, and TOPCKGEN mapped and powered. Rejecting D3 calls starves
   * MtkMusb20Host AW35615 Type-C CC/DRP polling and breaks USB hot-plug! */
  if (!m_Started || !m_I2c6Va || !m_ImpcVa) {
    KeReleaseMutex(&m_HwMutex, FALSE);
    return STATUS_DEVICE_NOT_READY;
  }

  /* Ensure TOPCKGEN I2C root clock is ungated even when Audio is idle in D3 */
  if (m_TopckgenVa && m_Ops.mmio_write32) {
    m_Ops.mmio_write32(m_Ops.ctx, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_10_CLR, MTK_AUD_TOP_I2C_PDN);
    m_Ops.mmio_write32(m_Ops.ctx, MTK_AUD_REG_TOPCKGEN, MTK_AUD_TOP_CLK_CFG_UPDATE1, MTK_AUD_TOP_I2C_UPD1);
  }

  if (Req->IsWrite) {
    ok = MtkAw87391AudioI2c6Aw35615Write(&m_Ops, &m_State, Req->Reg, Req->Data, Req->Len);
  } else {
    ok = MtkAw87391AudioI2c6Aw35615Read(&m_Ops, &m_State, Req->Reg, Resp->Data, Req->Len);
  }
  KeReleaseMutex(&m_HwMutex, FALSE);

  if (!ok) {
    Resp->StatusOk = 0u;
    Resp->Len = 0u;
    return STATUS_IO_DEVICE_ERROR;
  }
  Resp->StatusOk = 1u;
  Resp->Len = Req->Len;
  return STATUS_SUCCESS;
}
