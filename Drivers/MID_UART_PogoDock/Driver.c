/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Experimental MT6789 UART2->Windows HID input. No UART/GPIO/clock writes.
 * Native profile requires the MT6789 FADT; VM profile never maps MMIO.
 */
#include <ntddk.h>
#include <wdf.h>
#include <vhf.h>
#include <aux_klib.h>
#include "Interface.h"
#include "PogoWire.h"
#include "ScrollSmooth.h"
#include "TouchSim.h"

typedef struct {
  VHFHANDLE Vhf;
  WDFTIMER Timer;
  WDFTIMER IdleTimer;
  WDFWORKITEM PowerWork;
  WDFSPINLOCK Lock;
  PUCHAR Uart;
  PVOID ConsoleCallback;
  volatile LONG Running;
  volatile LONG DisplayOff;
  ULONGLONG LastActiveMs;
  MID_POGO_WIRE Wire;
  MID_POGO_STATUS Status;
  MID_POGO_SCROLL Scroll;
  MID_POGO_TOUCH Touch;
  UCHAR Buttons;
  BOOLEAN KeyHeld;
  MID_POGO_RAWLOG Raw;
  MID_POGO_FRAMELOG Frames;
} MID_POGO_CONTEXT;
/* GUID_CONSOLE_DISPLAY_STATE (0=OFF, 1=ON, 2=DIM). */
static const GUID gPogoConsoleDisplayGuid = {
  0x6FE69556U,0x704AU,0x47A0U,{0x8FU,0x24U,0xC2U,0x8DU,0x93U,0x6FU,0xDAU,0x47U}
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MID_POGO_CONTEXT,Context);
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD AddDevice;
EVT_WDF_DEVICE_PREPARE_HARDWARE Prepare;
EVT_WDF_DEVICE_RELEASE_HARDWARE Release;
EVT_WDF_DEVICE_D0_ENTRY D0Entry;
EVT_WDF_DEVICE_D0_EXIT D0Exit;
EVT_WDF_OBJECT_CONTEXT_CLEANUP Cleanup;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Ioctl;
EVT_WDF_TIMER Poll;
EVT_WDF_WORKITEM PowerWork;
EVT_VHF_ASYNC_OPERATION GetFeature;
EVT_VHF_ASYNC_OPERATION SetFeature;

/* Guest-only breadcrumbs distinguish image-loader failures from KMDF failures. */
static UNICODE_STRING ServicePath;
static WCHAR ServicePathBuffer[512];
static VOID Trace(PCWSTR Name,NTSTATUS Status) {
  OBJECT_ATTRIBUTES Attributes;HANDLE Key;UNICODE_STRING Value;
  InitializeObjectAttributes(&Attributes,&ServicePath,OBJ_CASE_INSENSITIVE|OBJ_KERNEL_HANDLE,NULL,NULL);
  if (!NT_SUCCESS(ZwOpenKey(&Key,KEY_SET_VALUE,&Attributes))) return;
  RtlInitUnicodeString(&Value,Name);
  ZwSetValueKey(Key,&Value,0,REG_DWORD,&Status,sizeof(Status));
  ZwClose(Key);
}

static UCHAR Descriptor[]={
  0x05,0x01,0x09,0x06,0xa1,0x01,0x85,0x01,0x05,0x07,
  0x19,0xe0,0x29,0xe7,0x15,0x00,0x25,0x01,
  0x75,0x01,0x95,0x08,0x81,0x02,
  0x75,0x08,0x95,0x01,0x81,0x03,
  0x15,0x00,0x26,0xe7,0x00,0x19,0x00,0x2a,0xe7,0x00,
  0x75,0x08,0x95,0x06,0x81,0x00,0xc0,
  /* ID 2: three buttons, five padding bits, signed relative X/Y, Wheel, AC Pan. */
  0x05,0x01,0x09,0x02,0xa1,0x01,0x85,0x02,
  0x09,0x01,0xa1,0x00,0x05,0x09,0x19,0x01,0x29,0x03,
  0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x03,0x81,0x02,
  0x75,0x05,0x95,0x01,0x81,0x03,
  0x05,0x01,0x09,0x30,0x09,0x31,0x15,0x80,0x25,0x7f,
  0x75,0x08,0x95,0x02,0x81,0x06,
  /* Wheel with Resolution Multiplier (feature, 0..119 -> 1..120 per notch). */
  0xa1,0x02,0x09,0x48,0x15,0x00,0x25,0x77,0x35,0x01,0x45,0x78,
  0x75,0x08,0x95,0x01,0xb1,0x02,
  0x35,0x00,0x45,0x00,0x09,0x38,0x15,0x81,0x25,0x7f,0x75,0x08,0x95,0x01,0x81,0x06,0xc0,
  /* AC Pan with its own Resolution Multiplier. */
  0xa1,0x02,0x09,0x48,0x15,0x00,0x25,0x77,0x35,0x01,0x45,0x78,
  0x75,0x08,0x95,0x01,0xb1,0x02,
  0x35,0x00,0x45,0x00,0x05,0x0c,0x0a,0x38,0x02,0x15,0x81,0x25,0x7f,0x75,0x08,0x95,0x01,0x81,0x06,0xc0,
  0xc0,0xc0
};

static BOOLEAN BoardMatches(VOID) {
  UCHAR Data[512],Sum=0; ULONG Length=0,I; NTSTATUS S;
  S=AuxKlibInitialize(); if (!NT_SUCCESS(S)) return FALSE;
  S=AuxKlibGetSystemFirmwareTable(0x41435049,0x50434146,Data,sizeof(Data),&Length);
  if (!NT_SUCCESS(S) || Length<36 || Length>sizeof(Data)) return FALSE;
  if (RtlCompareMemory(Data,"FACP",4)!=4 ||
      RtlCompareMemory(Data+10,"EDK2  ",6)!=6 ||
      RtlCompareMemory(Data+16,"BOCHS ",6)==6 ||
      RtlCompareMemory(Data+16,"BXPC  ",6)==6) return FALSE;
  for (I=0;I<Length;++I) Sum=(UCHAR)(Sum+Data[I]);
  return Sum==0;
}

static NTSTATUS Submit(MID_POGO_CONTEXT *C,UCHAR Id,UCHAR *Report) {
  HID_XFER_PACKET Packet; NTSTATUS S;UCHAR HidReport[9];ULONG Length;
  if (Id!=1 && Id!=2) return STATUS_INVALID_PARAMETER;
  Length=Id==1 ? 8:5;
  /* VHF receives the report ID followed by that collection's payload. */
  HidReport[0]=Id;RtlCopyMemory(HidReport+1,Report,Length);
  RtlZeroMemory(&Packet,sizeof(Packet));
  Packet.reportBuffer=HidReport;Packet.reportBufferLen=Length+1;Packet.reportId=Id;
  S=VhfReadReportSubmit(C->Vhf,&Packet);
  WdfSpinLockAcquire(C->Lock);
  if (NT_SUCCESS(S)) ++C->Status.Submitted;
  else C->Status.Fault=(ULONG)S;
  WdfSpinLockRelease(C->Lock);
  return S;
}

static BOOLEAN IsPogoDisplaySuspended(MID_POGO_CONTEXT *C) {
  return (InterlockedCompareExchange(&C->DisplayOff,0,0)!=0) ? TRUE : FALSE;
}

static NTSTATUS NTAPI OnPogoPowerSetting(_In_ LPCGUID SettingGuid,_In_reads_bytes_(ValueLength) PVOID Value,
                                         _In_ ULONG ValueLength,_Inout_opt_ PVOID Ctx) {
  MID_POGO_CONTEXT *C=(MID_POGO_CONTEXT *)Ctx; ULONG Val; LONG Next;
  if (!C || !SettingGuid || !Value || ValueLength<sizeof(ULONG)) return STATUS_SUCCESS;
  Val=*(const ULONG *)Value;
  if (RtlEqualMemory(SettingGuid,&gPogoConsoleDisplayGuid,sizeof(GUID))) {
    Next=(Val==0U)?1:0;
    if (InterlockedExchange(&C->DisplayOff,Next)!=Next && C->PowerWork) WdfWorkItemEnqueue(C->PowerWork);
  }
  return STATUS_SUCCESS;
}

VOID PowerWork(WDFWORKITEM WorkItem) {
  MID_POGO_CONTEXT *C=Context(WdfWorkItemGetParentObject(WorkItem));
  if (!C || !InterlockedCompareExchange(&C->Running,0,0)) return;
  if (IsPogoDisplaySuspended(C)) {
    UCHAR Empty[8]={0}; BOOLEAN HadKey,HadBtn;
    if (C->Timer) WdfTimerStop(C->Timer,TRUE);
    if (C->IdleTimer) WdfTimerStop(C->IdleTimer,TRUE);
    WdfSpinLockAcquire(C->Lock);
    HadKey=C->KeyHeld; HadBtn=(C->Buttons!=0);
    C->KeyHeld=FALSE; C->Buttons=0; C->Wire.Count=0;
    WdfSpinLockRelease(C->Lock);
    /* Never submit empty HID reports when nothing is held: submitting a report
     * during GUID_CONSOLE_DISPLAY_STATE=0 updates win32k lastInput and wakes the screen! */
    if (C->Vhf) {
      if (HadKey) Submit(C,1,Empty);
      if (HadBtn) Submit(C,2,Empty);
    }
  } else if (C->Status.HardwareMode && C->Uart) {
    ULONG I;
    /* Drain any stale UART bytes buffered while display was OFF. */
    for (I=0;I<64;++I) {
      ULONG Lsr=READ_REGISTER_ULONG((PULONG)(C->Uart+0x14));
      if (Lsr==0xffffffff || !(Lsr&1)) break;
      (VOID)READ_REGISTER_ULONG((PULONG)C->Uart);
    }
    WdfSpinLockAcquire(C->Lock);
    C->Wire.Count=0;
    C->LastActiveMs=(ULONGLONG)(KeQueryInterruptTime()/10000);
    WdfSpinLockRelease(C->Lock);
    if (C->IdleTimer) {
      if (C->Timer) (VOID)WdfTimerStop(C->Timer,FALSE);
      WdfTimerStart(C->IdleTimer,WDF_REL_TIMEOUT_IN_MS(25));
    } else if (C->Timer) WdfTimerStart(C->Timer,WDF_REL_TIMEOUT_IN_MS(4));
  }
}

VOID Poll(WDFTIMER Timer) {
  MID_POGO_CONTEXT *C=Context(WdfTimerGetParentObject(Timer));
  ULONG I,Lsr; UCHAR B,Report[8]; int Ready; BOOLEAN Active=FALSE;
  ULONGLONG NowMs=(ULONGLONG)(KeQueryInterruptTime()/10000);
  if (!InterlockedCompareExchange(&C->Running,0,0) || IsPogoDisplaySuspended(C) || !C->Uart || !C->Vhf) return;
  for (I=0;I<256;++I) {
    Lsr=READ_REGISTER_ULONG((PULONG)(C->Uart+0x14));
    WdfSpinLockAcquire(C->Lock);C->Status.Lsr=Lsr;WdfSpinLockRelease(C->Lock);
    if (Lsr==0xffffffff) {
      WdfSpinLockAcquire(C->Lock);C->Status.Fault=(ULONG)STATUS_IO_DEVICE_ERROR;WdfSpinLockRelease(C->Lock);
      return;
    }
    if (!(Lsr&1)) break;
    Active=TRUE;
    B=(UCHAR)READ_REGISTER_ULONG((PULONG)C->Uart);
    WdfSpinLockAcquire(C->Lock);
    ++C->Status.RxBytes;
    C->Raw.Time[C->Raw.Head]=(ULONG)NowMs;C->Raw.Byte[C->Raw.Head]=B;
    C->Raw.Head=(C->Raw.Head+1)%MID_POGO_RAWLOG_ENTRIES;++C->Raw.Total;
    if (Lsr&0x1e) {++C->Status.Errors;C->Wire.Count=0;Ready=0;}
    else {
      UCHAR Before=C->Wire.Count;
      Ready=MidPogoWireFeed(&C->Wire,B,(ULONG)NowMs,Report);
      if (Before && !C->Wire.Count) {
        ULONG Slot=C->Frames.Head;
        C->Frames.Time[Slot]=(ULONG)NowMs;
        RtlCopyMemory(C->Frames.Data[Slot],C->Wire.Bytes,sizeof(C->Frames.Data[Slot]));
        C->Frames.Head=(Slot+1)%MID_POGO_FRAMELOG_ENTRIES;++C->Frames.Total;
      }
    }
    if (Ready) ++C->Status.Reports;
    if (Ready==1) {
      ULONG K; BOOLEAN Any=FALSE;
      for (K=0;K<8;++K) if (Report[K]) {Any=TRUE;break;}
      C->KeyHeld=Any;
    } else if (Ready==2) {
      /* Rebuild touch state; scroll codes become hand-tracking hi-res steps and a lift can start a glide. */
      MidPogoTouchFrame(&C->Touch,&C->Scroll,Report[0],(signed char)Report[1],(signed char)Report[2],
                    (signed char)Report[3],(signed char)Report[4],(ULONG)NowMs);
      Report[3]=0;Report[4]=0;
      if (Report[0]==C->Buttons && !Report[1] && !Report[2]) Ready=0;
      C->Buttons=Report[0];
    }
    WdfSpinLockRelease(C->Lock);
    if (Ready) Submit(C,(UCHAR)Ready,Report);
  }
  /* High-res 4 ms poll (250 Hz) while active; back off to coalesced 25 ms when idle > 2 s,
   * and stop completely (0 Hz) during Display OFF / Modern Standby LPE. */
  {
    ULONG Round,Ms=(ULONG)NowMs;
    for (Round=0;Round<4;++Round) {
      UCHAR Out[8]={0};int W,P;
      WdfSpinLockAcquire(C->Lock);
      if (!Round) MidPogoTouchTick(&C->Touch,Ms);
      W=MidPogoScrollTick(&C->Scroll,0,Ms);P=MidPogoScrollTick(&C->Scroll,1,Ms);
      Out[0]=C->Buttons;Out[3]=(UCHAR)(signed char)W;Out[4]=(UCHAR)(signed char)P;
      if (C->Touch.Touching || C->Touch.Held || C->Buttons || W || P) Active=TRUE;
      WdfSpinLockRelease(C->Lock);
      if (W || P) Submit(C,2,Out);
      if (W<127 && W>-127 && P<127 && P>-127) break;
    }
  }
  if (InterlockedCompareExchange(&C->Running,0,0) && !IsPogoDisplaySuspended(C)) {
    BOOLEAN KeepFast;
    WdfSpinLockAcquire(C->Lock);
    if (Active) C->LastActiveMs=NowMs;
    KeepFast=(NowMs - C->LastActiveMs < 2000ULL) ? TRUE : FALSE;
    WdfSpinLockRelease(C->Lock);
    if (KeepFast || !C->IdleTimer) {
      if (C->IdleTimer) (VOID)WdfTimerStop(C->IdleTimer,FALSE);
      WdfTimerStart(C->Timer,WDF_REL_TIMEOUT_IN_MS(4));
    } else {
      if (C->Timer) (VOID)WdfTimerStop(C->Timer,FALSE);
      WdfTimerStart(C->IdleTimer,WDF_REL_TIMEOUT_IN_MS(25));
    }
  }
}

static BOOLEAN FeatureOk(PHID_XFER_PACKET Packet,ULONG Length) {
  /* The buffer's first byte is only meaningful for writes, so trust reportId and length. */
  return Packet && Packet->reportBuffer && Packet->reportId==2 && Packet->reportBufferLen>=Length;
}
static VOID NoteBad(MID_POGO_CONTEXT *C,PHID_XFER_PACKET Packet) {
  WdfSpinLockAcquire(C->Lock);++C->Raw.FeatureBad;
  C->Raw.BadInfo=Packet ? ((ULONG)Packet->reportId<<16)|(Packet->reportBufferLen&0xffff):0xffffffff;
  WdfSpinLockRelease(C->Lock);
}
VOID GetFeature(PVOID Client,VHFOPERATIONHANDLE Handle,PVOID Operation,PHID_XFER_PACKET Packet) {
  MID_POGO_CONTEXT *C=(MID_POGO_CONTEXT *)Client;NTSTATUS S=STATUS_INVALID_PARAMETER;
  UNREFERENCED_PARAMETER(Operation);
  if (FeatureOk(Packet,3)) {
    WdfSpinLockAcquire(C->Lock);
    ++C->Raw.FeatureGets;
    Packet->reportBuffer[0]=2;
    Packet->reportBuffer[1]=(UCHAR)(C->Scroll.Multiplier[0]-1);
    Packet->reportBuffer[2]=(UCHAR)(C->Scroll.Multiplier[1]-1);
    WdfSpinLockRelease(C->Lock);
    Packet->reportBufferLen=3;S=STATUS_SUCCESS;
  }
  if (!NT_SUCCESS(S)) NoteBad(C,Packet);
  VhfAsyncOperationComplete(Handle,S);
}
VOID SetFeature(PVOID Client,VHFOPERATIONHANDLE Handle,PVOID Operation,PHID_XFER_PACKET Packet) {
  MID_POGO_CONTEXT *C=(MID_POGO_CONTEXT *)Client;NTSTATUS S=STATUS_INVALID_PARAMETER;
  UNREFERENCED_PARAMETER(Operation);
  if (FeatureOk(Packet,3)) {
    WdfSpinLockAcquire(C->Lock);
    ++C->Raw.FeatureSets;
    MidPogoScrollSetResolution(&C->Scroll,0,Packet->reportBuffer[1]);
    MidPogoScrollSetResolution(&C->Scroll,1,Packet->reportBuffer[2]);
    WdfSpinLockRelease(C->Lock);
    S=STATUS_SUCCESS;
  }
  if (!NT_SUCCESS(S)) NoteBad(C,Packet);
  VhfAsyncOperationComplete(Handle,S);
}

NTSTATUS Prepare(WDFDEVICE Device,WDFCMRESLIST Raw,WDFCMRESLIST Translated) {
  MID_POGO_CONTEXT *C=Context(Device);PHYSICAL_ADDRESS Base;ULONG Count,I,Len=0x1000;
  BOOLEAN HasAcpiMem=FALSE;
  UNREFERENCED_PARAMETER(Raw);
  if (!C->Status.HardwareMode) return STATUS_SUCCESS;
  if (!BoardMatches()) return STATUS_NOT_SUPPORTED;
  Base.QuadPart=0x11004000;
  if (Translated) {
    Count=WdfCmResourceListGetCount(Translated);
    for (I=0;I<Count;++I) {
      PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc=WdfCmResourceListGetDescriptor(Translated,I);
      if (Desc && Desc->Type==CmResourceTypeMemory) {
        if (Desc->u.Memory.Start.QuadPart==0x11004000 && Desc->u.Memory.Length>=0x1000) {
          Base=Desc->u.Memory.Start;Len=Desc->u.Memory.Length;HasAcpiMem=TRUE;break;
        }
      }
    }
    if (Count>0 && !HasAcpiMem) return STATUS_DEVICE_CONFIGURATION_ERROR;
  }
  C->Uart=MmMapIoSpace(Base,Len,MmNonCached);
  if (!C->Uart) return STATUS_INSUFFICIENT_RESOURCES;
  /* EFI left UART2 in eight-bit mode. Preserve inherited baud/pin/power setup. */
  if ((READ_REGISTER_ULONG((PULONG)(C->Uart+0x0c))&0xff)!=3) {
    MmUnmapIoSpace(C->Uart,Len);C->Uart=NULL;return STATUS_DEVICE_NOT_READY;
  }
  return STATUS_SUCCESS;
}
NTSTATUS Release(WDFDEVICE Device,WDFCMRESLIST Translated) {
  MID_POGO_CONTEXT *C=Context(Device);UNREFERENCED_PARAMETER(Translated);
  InterlockedExchange(&C->Running,0);
  if (C->Timer) WdfTimerStop(C->Timer,TRUE);
  if (C->IdleTimer) WdfTimerStop(C->IdleTimer,TRUE);
  if (C->Uart) {MmUnmapIoSpace(C->Uart,0x1000);C->Uart=NULL;}
  return STATUS_SUCCESS;
}
NTSTATUS D0Entry(WDFDEVICE Device,WDF_POWER_DEVICE_STATE Previous) {
  MID_POGO_CONTEXT *C=Context(Device);UNREFERENCED_PARAMETER(Previous);
  InterlockedExchange(&C->DisplayOff,0);
  InterlockedExchange(&C->Running,1);
  WdfSpinLockAcquire(C->Lock);
  C->LastActiveMs=(ULONGLONG)(KeQueryInterruptTime()/10000);
  WdfSpinLockRelease(C->Lock);
  if (!C->ConsoleCallback) {
    (VOID)PoRegisterPowerSettingCallback(WdfDeviceWdmGetDeviceObject(Device),&gPogoConsoleDisplayGuid,
                                         OnPogoPowerSetting,C,&C->ConsoleCallback);
  }
  if (C->Status.HardwareMode && C->Uart && !IsPogoDisplaySuspended(C)) {
    WdfTimerStart(C->IdleTimer ? C->IdleTimer : C->Timer,WDF_REL_TIMEOUT_IN_MS(25));
  }
  return STATUS_SUCCESS;
}
NTSTATUS D0Exit(WDFDEVICE Device,WDF_POWER_DEVICE_STATE Target) {
  MID_POGO_CONTEXT *C=Context(Device);UCHAR Empty[8]={0};BOOLEAN HadKey,HadBtn;UNREFERENCED_PARAMETER(Target);
  if (C->ConsoleCallback) {(VOID)PoUnregisterPowerSettingCallback(C->ConsoleCallback);C->ConsoleCallback=NULL;}
  InterlockedExchange(&C->Running,0);
  if (C->PowerWork) WdfWorkItemFlush(C->PowerWork);
  if (C->Timer) WdfTimerStop(C->Timer,TRUE);
  if (C->IdleTimer) WdfTimerStop(C->IdleTimer,TRUE);
  WdfSpinLockAcquire(C->Lock);
  HadKey=C->KeyHeld; HadBtn=(C->Buttons!=0);
  C->KeyHeld=FALSE; C->Buttons=0;
  WdfSpinLockRelease(C->Lock);
  if (C->Vhf) {
    if (HadKey) Submit(C,1,Empty);
    if (HadBtn) Submit(C,2,Empty);
  }
  return STATUS_SUCCESS;
}
VOID Cleanup(WDFOBJECT Object) {
  MID_POGO_CONTEXT *C=Context(Object);
  InterlockedExchange(&C->Running,0);
  if (C->Timer) WdfTimerStop(C->Timer,TRUE);
  if (C->IdleTimer) WdfTimerStop(C->IdleTimer,TRUE);
  if (C->Vhf) {VhfDelete(C->Vhf,TRUE);C->Vhf=NULL;}
}

VOID Ioctl(WDFQUEUE Queue,WDFREQUEST Request,size_t Out,size_t In,ULONG Code) {
  MID_POGO_CONTEXT *C=Context(WdfIoQueueGetDevice(Queue));
  PVOID Buffer;NTSTATUS S=STATUS_INVALID_DEVICE_REQUEST;ULONG_PTR Bytes=0;
  UNREFERENCED_PARAMETER(Out);UNREFERENCED_PARAMETER(In);
  if (Code==MID_POGO_IOCTL_STATUS) {
    S=WdfRequestRetrieveOutputBuffer(Request,sizeof(MID_POGO_STATUS),&Buffer,NULL);
    if (NT_SUCCESS(S)) {
      WdfSpinLockAcquire(C->Lock);RtlCopyMemory(Buffer,&C->Status,sizeof(C->Status));WdfSpinLockRelease(C->Lock);
      Bytes=sizeof(C->Status);
    }
  } else if (Code==MID_POGO_IOCTL_RAWLOG) {
    S=WdfRequestRetrieveOutputBuffer(Request,sizeof(MID_POGO_RAWLOG),&Buffer,NULL);
    if (NT_SUCCESS(S)) {
      WdfSpinLockAcquire(C->Lock);C->Raw.WheelMult=C->Scroll.Multiplier[0];C->Raw.PanMult=C->Scroll.Multiplier[1];C->Raw.Touching=C->Touch.Touching;C->Raw.Mode=C->Touch.Mode;C->Raw.Held=C->Touch.Held;C->Raw.Touches=C->Touch.Touches;C->Raw.Lifts=C->Touch.Lifts;C->Raw.Flicks=C->Touch.Flicks;C->Raw.Holds=C->Touch.Holds;C->Raw.VirtX=C->Touch.X;C->Raw.VirtY=C->Touch.Y;C->Raw.VelX=C->Touch.Vx;C->Raw.VelY=C->Touch.Vy;RtlCopyMemory(Buffer,&C->Raw,sizeof(C->Raw));WdfSpinLockRelease(C->Lock);
      Bytes=sizeof(C->Raw);
    }
  } else if (Code==MID_POGO_IOCTL_FRAMELOG) {
    S=WdfRequestRetrieveOutputBuffer(Request,sizeof(MID_POGO_FRAMELOG),&Buffer,NULL);
    if (NT_SUCCESS(S)) {
      WdfSpinLockAcquire(C->Lock);RtlCopyMemory(Buffer,&C->Frames,sizeof(C->Frames));WdfSpinLockRelease(C->Lock);
      Bytes=sizeof(C->Frames);
    }
  } else if (Code==MID_POGO_IOCTL_VM_REPORT && !C->Status.HardwareMode) {
    S=WdfRequestRetrieveInputBuffer(Request,8,&Buffer,NULL);
    if (NT_SUCCESS(S)) S=Submit(C,1,Buffer);
  } else if (Code==MID_POGO_IOCTL_VM_WIRE && !C->Status.HardwareMode) {
    UCHAR Report[8];MID_POGO_WIRE Wire={0};ULONG I;int Ready=0;
    S=WdfRequestRetrieveInputBuffer(Request,2,&Buffer,NULL);
    if (NT_SUCCESS(S)) {
      /* VM-only complete raw frame exercises the actual UART parser, with no
       * MMIO access. This IOCTL remains unavailable on the physical tablet. */
      if (In>10 || ((UCHAR *)Buffer)[0]+1!=In) S=STATUS_INVALID_PARAMETER;
      else {
        for (I=0;I<In;++I) Ready=MidPogoWireFeed(&Wire,((UCHAR *)Buffer)[I],I,Report);
        S=Ready ? Submit(C,(UCHAR)Ready,Report):STATUS_INVALID_PARAMETER;
      }
    }
  }
  WdfRequestCompleteWithInformation(Request,S,Bytes);
}

NTSTATUS AddDevice(WDFDRIVER Driver,PWDFDEVICE_INIT Init) {
  WDFDEVICE Device;MID_POGO_CONTEXT *C;WDF_OBJECT_ATTRIBUTES Attr,ChildAttr;
  WDF_PNPPOWER_EVENT_CALLBACKS Pnp;WDF_IO_QUEUE_CONFIG Queue;
  WDF_TIMER_CONFIG Timer;VHF_CONFIG Vhf;WDFKEY Key;ULONG Mode=0;NTSTATUS S;
  DECLARE_CONST_UNICODE_STRING(Name,L"\\DosDevices\\MidUartPogo");
  DECLARE_CONST_UNICODE_STRING(DeviceName,L"\\Device\\MidUartPogo");
  DECLARE_CONST_UNICODE_STRING(Security,L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
  DECLARE_CONST_UNICODE_STRING(Value,L"HardwareMode");
  Trace(L"MidPogoAddEntered",STATUS_SUCCESS);
  S=WdfDriverOpenParametersRegistryKey(Driver,KEY_READ,WDF_NO_OBJECT_ATTRIBUTES,&Key);
  if (NT_SUCCESS(S)) {WdfRegistryQueryULong(Key,&Value,&Mode);WdfRegistryClose(Key);}
  if (Mode>1 || (Mode && !BoardMatches())) return STATUS_NOT_SUPPORTED;
  WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&Pnp);
  Pnp.EvtDevicePrepareHardware=Prepare;Pnp.EvtDeviceReleaseHardware=Release;
  Pnp.EvtDeviceD0Entry=D0Entry;Pnp.EvtDeviceD0Exit=D0Exit;
  WdfDeviceInitSetPnpPowerEventCallbacks(Init,&Pnp);
  WdfDeviceInitSetDeviceType(Init,FILE_DEVICE_UNKNOWN);
  S=WdfDeviceInitAssignName(Init,&DeviceName);if (!NT_SUCCESS(S)) return S;
  S=WdfDeviceInitAssignSDDLString(Init,&Security);if (!NT_SUCCESS(S)) return S;
  WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attr,MID_POGO_CONTEXT);
  Attr.EvtCleanupCallback=Cleanup;
  S=WdfDeviceCreate(&Init,&Attr,&Device);if (!NT_SUCCESS(S)) return S;
  C=Context(Device);C->Status.Size=sizeof(C->Status);C->Status.Version=1;C->Status.HardwareMode=Mode;MidPogoScrollInit(&C->Scroll,8,0);MidPogoTouchInit(&C->Touch);C->Raw.Size=sizeof(C->Raw);C->Frames.Size=sizeof(C->Frames);
  WDF_OBJECT_ATTRIBUTES_INIT(&ChildAttr);ChildAttr.ParentObject=Device;
  S=WdfSpinLockCreate(&ChildAttr,&C->Lock);if (!NT_SUCCESS(S)) return S;
  S=WdfDeviceCreateSymbolicLink(Device,&Name);if (!NT_SUCCESS(S)) return S;
  WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&Queue,WdfIoQueueDispatchSequential);
  Queue.EvtIoDeviceControl=Ioctl;
  S=WdfIoQueueCreate(Device,&Queue,WDF_NO_OBJECT_ATTRIBUTES,NULL);if (!NT_SUCCESS(S)) return S;
  WDF_TIMER_CONFIG_INIT(&Timer,Poll);Timer.AutomaticSerialization=FALSE;
  Timer.TolerableDelay=0;Timer.UseHighResolutionTimer=TRUE;
  S=WdfTimerCreate(&Timer,&ChildAttr,&C->Timer);
  if (!NT_SUCCESS(S)) {
    Timer.UseHighResolutionTimer=FALSE;
    S=WdfTimerCreate(&Timer,&ChildAttr,&C->Timer);
  }
  if (!NT_SUCCESS(S)) return S;
  WDF_TIMER_CONFIG_INIT(&Timer,Poll);Timer.AutomaticSerialization=FALSE;
  Timer.TolerableDelay=10;Timer.UseHighResolutionTimer=FALSE;
  S=WdfTimerCreate(&Timer,&ChildAttr,&C->IdleTimer);
  if (!NT_SUCCESS(S)) return S;
  {
    WDF_WORKITEM_CONFIG Wcfg;
    WDF_WORKITEM_CONFIG_INIT(&Wcfg,PowerWork);Wcfg.AutomaticSerialization=FALSE;
    S=WdfWorkItemCreate(&Wcfg,&ChildAttr,&C->PowerWork);
    if (!NT_SUCCESS(S)) return S;
  }
  VHF_CONFIG_INIT(&Vhf,WdfDeviceWdmGetDeviceObject(Device),sizeof(Descriptor),Descriptor);
  Vhf.VersionNumber=1;Vhf.VhfClientContext=C;
  Vhf.EvtVhfAsyncOperationGetFeature=GetFeature;Vhf.EvtVhfAsyncOperationSetFeature=SetFeature;
  S=VhfCreate(&Vhf,&C->Vhf);if (!NT_SUCCESS(S)) return S;
  S=VhfStart(C->Vhf);Trace(L"MidPogoVhfStarted",S);return S;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject,PUNICODE_STRING RegistryPath) {
  WDF_DRIVER_CONFIG Config;NTSTATUS S;
  if (RegistryPath->Length>sizeof(ServicePathBuffer)-sizeof(WCHAR)) return STATUS_NAME_TOO_LONG;
  RtlCopyMemory(ServicePathBuffer,RegistryPath->Buffer,RegistryPath->Length);
  RtlInitUnicodeString(&ServicePath,ServicePathBuffer);
  Trace(L"MidPogoEntryEntered",STATUS_SUCCESS);
  WDF_DRIVER_CONFIG_INIT(&Config,AddDevice);
  S=WdfDriverCreate(DriverObject,RegistryPath,WDF_NO_OBJECT_ATTRIBUTES,&Config,WDF_NO_HANDLE);
  Trace(L"MidPogoCreateResult",S);return S;
}

