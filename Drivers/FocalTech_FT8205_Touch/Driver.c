/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Experimental MT6789 SPI touchscreen source driver. Not release-ready.
 * Resource ownership, power handoff and physical calibration require native
 * validation. It does not reset the sensor or upload firmware. */
#include <ntddk.h>
#include <wdf.h>
#include <vhf.h>
#include <aux_klib.h>
#include "TouchHidDescriptor.h"
#include "TouchHidFrame.h"
#include "TouchPenHid.h"
#include "TouchStatus.h"
#include "Core/FocalTechFrame.h"
#include "Core/MtkSpiFrameProbe.h"

typedef struct {
 VHFHANDLE Vhf;WDFTIMER Timer;WDFWORKITEM PowerWork;WDFSPINLOCK StatusLock;PUCHAR Spi;ULONG SpiLength;
 PVOID ConsoleCallback;volatile LONG DisplayOff;
 UCHAR Descriptor[FT8205_TOUCH_HID_DESCRIPTOR_MAX];USHORT DescriptorLength;
 FT8205_TOUCH_STATE State;FT8205_PEN_STATE Pen;BOOLEAN Running;ULONG InvalidFrames;FT8205_TOUCH_STATUS Status;
} FT8205_CONTEXT;
/* GUID_CONSOLE_DISPLAY_STATE (0=OFF, 1=ON, 2=DIM); never use 0x02731015 (GUID_MONITOR_POWER_ON, 1=ON). */
static const GUID gTouchConsoleDisplayGuid = {
 0x6FE69556U,0x704AU,0x47A0U,{0x8FU,0x24U,0xC2U,0x8DU,0x93U,0x6FU,0xDAU,0x47U}
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FT8205_CONTEXT,Context);
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD AddDevice;
EVT_WDF_DEVICE_PREPARE_HARDWARE Prepare;
EVT_WDF_DEVICE_RELEASE_HARDWARE Release;
EVT_WDF_DEVICE_D0_ENTRY D0Entry;
EVT_WDF_DEVICE_D0_EXIT D0Exit;
EVT_WDF_OBJECT_CONTEXT_CLEANUP Cleanup;
EVT_WDF_TIMER Poll;
EVT_WDF_WORKITEM PowerWork;
EVT_VHF_ASYNC_OPERATION GetFeature;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Ioctl;
#ifdef FT8205_TOUCH_VM_TEST
#define FT8205_VM_INJECT CTL_CODE(FILE_DEVICE_UNKNOWN,0x920,METHOD_BUFFERED,FILE_WRITE_DATA)
#endif

static BOOLEAN BoardMatches(VOID){
#ifdef FT8205_TOUCH_VM_TEST
 return TRUE;
#else
 UCHAR Data[512],Sum=0;ULONG Length=0,I;NTSTATUS S=AuxKlibInitialize();
 if(!NT_SUCCESS(S))return FALSE;
 S=AuxKlibGetSystemFirmwareTable(0x41435049,0x50434146,Data,sizeof(Data),&Length);
 if(!NT_SUCCESS(S)||Length<36||Length>sizeof(Data)||RtlCompareMemory(Data,"FACP",4)!=4||
    RtlCompareMemory(Data+10,"EDK2  ",6)!=6||RtlCompareMemory(Data+16,"BOCHS ",6)==6||RtlCompareMemory(Data+16,"BXPC  ",6)==6)return FALSE;
 for(I=0;I<Length;I++)Sum=(UCHAR)(Sum+Data[I]);return Sum==0;
#endif
}
static int SpiRead(void *p,uint32_t off,uint32_t *value){
 FT8205_CONTEXT *c=p;if(!c->Spi||!value||off>0x28 || (off&3))return 0;
 *value=READ_REGISTER_ULONG((PULONG)(c->Spi+off));return 1;
}
static int SpiWrite(void *p,uint32_t off,uint32_t value){
 FT8205_CONTEXT *c=p;if(!c->Spi||(off!=0&&off!=4&&off!=0x10&&off!=0x18&&off!=0x24&&off!=0x28))return 0;
 WRITE_REGISTER_ULONG((PULONG)(c->Spi+off),value);return 1;
}
static void SpiStall(void *p,uint32_t us){UNREFERENCED_PARAMETER(p);KeStallExecutionProcessor(us);}
static NTSTATUS Submit(FT8205_CONTEXT *c,UCHAR *report){
 HID_XFER_PACKET packet;NTSTATUS s;RtlZeroMemory(&packet,sizeof(packet));
 if(report[0]!=1 && report[0]!=3)return STATUS_INVALID_PARAMETER;
 packet.reportId=report[0];packet.reportBuffer=report;packet.reportBufferLen=report[0]==1?FT8205_HID_REPORT_BYTES:FT8205_PEN_REPORT_BYTES;
 s=VhfReadReportSubmit(c->Vhf,&packet);
 WdfSpinLockAcquire(c->StatusLock);if(NT_SUCCESS(s))c->Status.Submits++;else c->Status.SubmitFailures++;
 if(report[0]==3){if(NT_SUCCESS(s))c->Status.PenSubmits++;else c->Status.PenSubmitFailures++;}
 WdfSpinLockRelease(c->StatusLock);return s;
}
static VOID StopOnError(FT8205_CONTEXT *c,ULONG reason){
 FT8205_TOUCH_STATE empty={0};FT8205_HID_FRAMES reports;FT8205_PEN_PREPARED pen;
 c->Running=FALSE;
 WdfSpinLockAcquire(c->StatusLock);c->Status.Running=0;c->Status.StopReason=reason;WdfSpinLockRelease(c->StatusLock);
 if(c->Vhf && c->State.ActiveMask && FocalTechTouchHidPrepare(&c->State,&empty,1200,1920,&reports) &&
    NT_SUCCESS(Submit(c,reports.Report[0])))RtlZeroMemory(&c->State,sizeof(c->State));
 if(c->Vhf && FocalTechPenHidRelease(&c->Pen,&pen) && pen.Emit && NT_SUCCESS(Submit(c,pen.Report)))c->Pen=pen.Next;
 DbgPrintEx(DPFLTR_IHVDRIVER_ID,DPFLTR_ERROR_LEVEL,"FocalTechFt8205: stopped, reason %lu\n",reason);
}
VOID GetFeature(PVOID Client,VHFOPERATIONHANDLE Handle,PVOID Operation,PHID_XFER_PACKET Packet){
 NTSTATUS s=STATUS_INVALID_PARAMETER;UNREFERENCED_PARAMETER(Client);UNREFERENCED_PARAMETER(Operation);
 if(Packet && Packet->reportId==2 && Packet->reportBuffer && Packet->reportBufferLen>=2){
  Packet->reportBuffer[0]=2;Packet->reportBuffer[1]=FT8205_TOUCH_MAX_CONTACTS;s=STATUS_SUCCESS;
 }
 VhfAsyncOperationComplete(Handle,s);
}
static VOID ProcessFrame(FT8205_CONTEXT *c,const UCHAR rx[MTK_SPI_FRAME_BYTES]){
 FT8205_TOUCH_FRAME frame;FT8205_TOUCH_STATE next;
 FT8205_TOUCH_CHANGES changes;FT8205_HID_FRAMES reports;FT8205_TOUCH_RESULT parse;FT8205_PEN_PREPARED pen;unsigned i;
 if(!c->Running||!c->Vhf)return;
 parse=FocalTechTouchParseFrameResponse(rx,MTK_SPI_FRAME_BYTES,&frame);
 WdfSpinLockAcquire(c->StatusLock);c->Status.LastParse=(ULONG)parse;
 if(parse==FT8205_TOUCH_OK){c->Status.Frames++;c->Status.LastActiveMask=frame.ActiveMask;
  if(frame.Count){c->Status.LastX=frame.Contacts[0].X;c->Status.LastY=frame.Contacts[0].Y;}}
 else if(parse==FT8205_TOUCH_PEN){c->Status.PenFrames++;c->Status.LastActiveMask=0;RtlCopyMemory(c->Status.LastPenPrefix,rx+7,sizeof(c->Status.LastPenPrefix));}
 else if(parse==FT8205_TOUCH_RECOVERY)c->Status.Recovery++;
 else if(parse==FT8205_TOUCH_UNSUPPORTED && rx[8]==0xff && rx[9]==0xff && rx[10]==0xff && rx[11]==0xff){c->Status.Idle++;c->Status.LastActiveMask=0;}
 else c->Status.Invalid++;
 WdfSpinLockRelease(c->StatusLock);
 if(parse==FT8205_TOUCH_OK){
  if(!FocalTechPenHidRelease(&c->Pen,&pen)){StopOnError(c,8);return;}
  if(pen.Emit){if(!NT_SUCCESS(Submit(c,pen.Report))){StopOnError(c,9);return;}c->Pen=pen.Next;}
  next=c->State;
  if(FocalTechTouchApplyFrame(&next,&frame,&changes)!=FT8205_TOUCH_OK){StopOnError(c,2);return;}
  /* Never submit empty idle HID reports when no contact is active before or after;
   * spamming empty reports at 125 Hz resets GetLastInputInfo() and blocks Display OFF / Modern Standby. */
  if(c->State.ActiveMask || next.ActiveMask){
   if(!FocalTechTouchHidPrepare(&c->State,&next,1200,1920,&reports)){StopOnError(c,2);return;}
   for(i=0;i<reports.Count;i++)if(!NT_SUCCESS(Submit(c,reports.Report[i]))){StopOnError(c,3);return;}
  }
  c->State=next;c->InvalidFrames=0;
 } else if(parse==FT8205_TOUCH_UNSUPPORTED && rx[8]==0xff && rx[9]==0xff && rx[10]==0xff && rx[11]==0xff){
  /* Stock all-FF marker releases slots after a CRC-valid read. */
  RtlZeroMemory(&next,sizeof(next));
  if(!FocalTechPenHidRelease(&c->Pen,&pen)){StopOnError(c,12);return;}
  if(pen.Emit){if(!NT_SUCCESS(Submit(c,pen.Report))){StopOnError(c,13);return;}c->Pen=pen.Next;}
  if(c->State.ActiveMask){
   if(!FocalTechTouchHidPrepare(&c->State,&next,1200,1920,&reports) || !NT_SUCCESS(Submit(c,reports.Report[0]))){StopOnError(c,4);return;}
   c->State=next;
  }
  c->InvalidFrames=0;
 } else if(parse==FT8205_TOUCH_PEN){
  /* Pen data has a different stock format and a separate HID collection. */
  RtlZeroMemory(&next,sizeof(next));
  if(c->State.ActiveMask){
   if(!FocalTechTouchHidPrepare(&c->State,&next,1200,1920,&reports) || !NT_SUCCESS(Submit(c,reports.Report[0]))){StopOnError(c,7);return;}
   c->State=next;
  }
  if(FocalTechPenHidPrepare(&c->Pen,rx+7,FT8205_TOUCH_SPI_FRAME_PAYLOAD,12009,19209,&pen)){
   if(pen.Emit){if(!NT_SUCCESS(Submit(c,pen.Report))){StopOnError(c,10);return;}c->Pen=pen.Next;}
  }else{
   WdfSpinLockAcquire(c->StatusLock);c->Status.PenInvalid++;WdfSpinLockRelease(c->StatusLock);
   if(FocalTechPenHidRelease(&c->Pen,&pen) && pen.Emit){if(!NT_SUCCESS(Submit(c,pen.Report))){StopOnError(c,11);return;}c->Pen=pen.Next;}
  }
  c->InvalidFrames=0;
 } else if(parse==FT8205_TOUCH_RECOVERY){StopOnError(c,5);return;}
 else if(++c->InvalidFrames>=3){StopOnError(c,6);return;}
}
static BOOLEAN IsDisplaySuspended(FT8205_CONTEXT *c){
 return (InterlockedCompareExchange(&c->DisplayOff,0,0)!=0)?TRUE:FALSE;
}
static NTSTATUS NTAPI OnTouchPowerSetting(_In_ LPCGUID SettingGuid,_In_reads_bytes_(ValueLength) PVOID Value,
                                          _In_ ULONG ValueLength,_Inout_opt_ PVOID Ctx){
 FT8205_CONTEXT *c=(FT8205_CONTEXT *)Ctx;ULONG val;LONG next;
 if(!c||!SettingGuid||!Value||ValueLength<sizeof(ULONG))return STATUS_SUCCESS;
 val=*(const ULONG *)Value;
 if(RtlEqualMemory(SettingGuid,&gTouchConsoleDisplayGuid,sizeof(GUID))){
  next=(val==0U)?1:0;
  if(InterlockedExchange(&c->DisplayOff,next)!=next && c->PowerWork)WdfWorkItemEnqueue(c->PowerWork);
 }
 return STATUS_SUCCESS;
}
VOID PowerWork(WDFWORKITEM WorkItem){
 FT8205_CONTEXT *c=Context(WdfWorkItemGetParentObject(WorkItem));
 if(!c||!c->Running)return;
 if(IsDisplaySuspended(c)){
  FT8205_TOUCH_STATE empty={0};FT8205_HID_FRAMES reports;FT8205_PEN_PREPARED pen;
  WdfTimerStop(c->Timer,TRUE);
  if(c->Vhf && c->State.ActiveMask && FocalTechTouchHidPrepare(&c->State,&empty,1200,1920,&reports))Submit(c,reports.Report[0]);
  if(c->Vhf && FocalTechPenHidRelease(&c->Pen,&pen) && pen.Emit)Submit(c,pen.Report);
  RtlZeroMemory(&c->State,sizeof(c->State));RtlZeroMemory(&c->Pen,sizeof(c->Pen));
 } else if(c->Spi){
  c->InvalidFrames=0;
  WdfTimerStart(c->Timer,WDF_REL_TIMEOUT_IN_MS(8));
 }
}
VOID Poll(WDFTIMER Timer){
 FT8205_CONTEXT *c=Context(WdfTimerGetParentObject(Timer));MTK_SPI_PROBE_IO io;
 UCHAR rx[MTK_SPI_FRAME_BYTES];MTK_SPI_PROBE_RESULT result;
 if(!c->Running||!c->Spi||!c->Vhf||IsDisplaySuspended(c))return;
 io=(MTK_SPI_PROBE_IO){SpiRead,SpiWrite,SpiStall,c};
 result=MtkSpiProbeFrame(&io,rx);
 WdfSpinLockAcquire(c->StatusLock);c->Status.Transfers++;c->Status.LastSpi=(ULONG)result;WdfSpinLockRelease(c->StatusLock);
 if(result!=MTK_SPI_PROBE_OK){StopOnError(c,1);return;}
 ProcessFrame(c,rx);
 if(c->Running && !IsDisplaySuspended(c)){
  ULONG nextMs=(c->State.ActiveMask || c->Pen.InContact)?5u:8u;
  WdfTimerStart(Timer,WDF_REL_TIMEOUT_IN_MS(nextMs));
 }
}
VOID Ioctl(WDFQUEUE Queue,WDFREQUEST Request,size_t Out,size_t In,ULONG Code){
 FT8205_CONTEXT *c=Context(WdfIoQueueGetDevice(Queue));PVOID data;NTSTATUS s=STATUS_INVALID_DEVICE_REQUEST;ULONG_PTR bytes=0;
 UNREFERENCED_PARAMETER(Out);UNREFERENCED_PARAMETER(In);
 if(Code==FT8205_TOUCH_IOCTL_STATUS){
  s=WdfRequestRetrieveOutputBuffer(Request,sizeof(c->Status),&data,NULL);
  if(NT_SUCCESS(s)){WdfSpinLockAcquire(c->StatusLock);RtlCopyMemory(data,&c->Status,sizeof(c->Status));WdfSpinLockRelease(c->StatusLock);bytes=sizeof(c->Status);}
 }
#ifdef FT8205_TOUCH_VM_TEST
 if(Code==FT8205_VM_INJECT && In==MTK_SPI_FRAME_BYTES){
  s=WdfRequestRetrieveInputBuffer(Request,MTK_SPI_FRAME_BYTES,&data,NULL);
  if(NT_SUCCESS(s)){ProcessFrame(c,data);s=c->Running?STATUS_SUCCESS:STATUS_IO_DEVICE_ERROR;}
 }
#endif
 WdfRequestCompleteWithInformation(Request,s,bytes);
}
NTSTATUS Prepare(WDFDEVICE Device,WDFCMRESLIST Raw,WDFCMRESLIST Translated){
 FT8205_CONTEXT *c=Context(Device);ULONG i,found=0;PCM_PARTIAL_RESOURCE_DESCRIPTOR d;PHYSICAL_ADDRESS base;
 UNREFERENCED_PARAMETER(Raw);if(!BoardMatches())return STATUS_NOT_SUPPORTED;
#ifdef FT8205_TOUCH_VM_TEST
 UNREFERENCED_PARAMETER(i);UNREFERENCED_PARAMETER(found);UNREFERENCED_PARAMETER(d);UNREFERENCED_PARAMETER(base);
 UNREFERENCED_PARAMETER(Translated);return STATUS_SUCCESS;
#endif
 for(i=0;i<WdfCmResourceListGetCount(Translated);i++){
  d=WdfCmResourceListGetDescriptor(Translated,i);
  if(d && d->Type==CmResourceTypeMemory){
   if(d->u.Memory.Start.QuadPart!=0x1100a000 || d->u.Memory.Length!=0x100 || found++)return STATUS_DEVICE_CONFIGURATION_ERROR;
   base=d->u.Memory.Start;c->SpiLength=d->u.Memory.Length;
  }
 }
 if(found!=1)return STATUS_DEVICE_CONFIGURATION_ERROR;
 c->Spi=MmMapIoSpace(base,c->SpiLength,MmNonCached);
 return c->Spi?STATUS_SUCCESS:STATUS_INSUFFICIENT_RESOURCES;
}
NTSTATUS Release(WDFDEVICE Device,WDFCMRESLIST Translated){
 FT8205_CONTEXT *c=Context(Device);UNREFERENCED_PARAMETER(Translated);c->Running=FALSE;WdfTimerStop(c->Timer,TRUE);
 if(c->Spi){MmUnmapIoSpace(c->Spi,c->SpiLength);c->Spi=NULL;}return STATUS_SUCCESS;
}
NTSTATUS D0Entry(WDFDEVICE Device,WDF_POWER_DEVICE_STATE Previous){
 FT8205_CONTEXT *c=Context(Device);UNREFERENCED_PARAMETER(Previous);
#ifdef FT8205_TOUCH_VM_TEST
 c->InvalidFrames=0;c->Running=TRUE;WdfSpinLockAcquire(c->StatusLock);c->Status.Running=1;WdfSpinLockRelease(c->StatusLock);return STATUS_SUCCESS;
#endif
 if(!c->Spi)return STATUS_DEVICE_NOT_READY;c->InvalidFrames=0;InterlockedExchange(&c->DisplayOff,0);c->Running=TRUE;
 WdfSpinLockAcquire(c->StatusLock);c->Status.Running=1;WdfSpinLockRelease(c->StatusLock);
 if(!c->ConsoleCallback){
  (VOID)PoRegisterPowerSettingCallback(WdfDeviceWdmGetDeviceObject(Device),&gTouchConsoleDisplayGuid,
                                       OnTouchPowerSetting,c,&c->ConsoleCallback);
 }
 if(!IsDisplaySuspended(c))WdfTimerStart(c->Timer,WDF_REL_TIMEOUT_IN_MS(8));
 return STATUS_SUCCESS;
}
NTSTATUS D0Exit(WDFDEVICE Device,WDF_POWER_DEVICE_STATE Target){
 FT8205_CONTEXT *c=Context(Device);FT8205_TOUCH_STATE empty={0};FT8205_HID_FRAMES reports;FT8205_PEN_PREPARED pen;UNREFERENCED_PARAMETER(Target);
 if(c->ConsoleCallback){(VOID)PoUnregisterPowerSettingCallback(c->ConsoleCallback);c->ConsoleCallback=NULL;}
 c->Running=FALSE;
 if(c->PowerWork)WdfWorkItemFlush(c->PowerWork);
 WdfTimerStop(c->Timer,TRUE);
 WdfSpinLockAcquire(c->StatusLock);c->Status.Running=0;WdfSpinLockRelease(c->StatusLock);
 if(c->Vhf && c->State.ActiveMask && FocalTechTouchHidPrepare(&c->State,&empty,1200,1920,&reports))Submit(c,reports.Report[0]);
 if(c->Vhf && FocalTechPenHidRelease(&c->Pen,&pen) && pen.Emit)Submit(c,pen.Report);
 RtlZeroMemory(&c->State,sizeof(c->State));RtlZeroMemory(&c->Pen,sizeof(c->Pen));return STATUS_SUCCESS;
}
VOID Cleanup(WDFOBJECT Object){FT8205_CONTEXT *c=Context(Object);if(c->Timer)WdfTimerStop(c->Timer,TRUE);if(c->Vhf){VhfDelete(c->Vhf,TRUE);c->Vhf=NULL;}}
NTSTATUS AddDevice(WDFDRIVER Driver,PWDFDEVICE_INIT Init){
 WDFDEVICE dev;FT8205_CONTEXT *c;WDF_PNPPOWER_EVENT_CALLBACKS pnp;WDF_OBJECT_ATTRIBUTES attr,tattr;
 WDF_TIMER_CONFIG timer;WDF_IO_QUEUE_CONFIG queue;VHF_CONFIG vhf;NTSTATUS s;size_t len;
#ifdef FT8205_TOUCH_VM_TEST
 DECLARE_CONST_UNICODE_STRING(name,L"\\Device\\FocalTechFt8205Vm");
 DECLARE_CONST_UNICODE_STRING(link,L"\\DosDevices\\FocalTechFt8205Vm");
#else
 DECLARE_CONST_UNICODE_STRING(name,L"\\Device\\FocalTechFt8205");
 DECLARE_CONST_UNICODE_STRING(link,L"\\DosDevices\\FocalTechFt8205");
#endif
 DECLARE_CONST_UNICODE_STRING(security,L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
 UNREFERENCED_PARAMETER(Driver);if(!BoardMatches())return STATUS_NOT_SUPPORTED;
 WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);pnp.EvtDevicePrepareHardware=Prepare;pnp.EvtDeviceReleaseHardware=Release;
 pnp.EvtDeviceD0Entry=D0Entry;pnp.EvtDeviceD0Exit=D0Exit;WdfDeviceInitSetPnpPowerEventCallbacks(Init,&pnp);
 s=WdfDeviceInitAssignName(Init,&name);if(!NT_SUCCESS(s))return s;
 s=WdfDeviceInitAssignSDDLString(Init,&security);if(!NT_SUCCESS(s))return s;
 WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,FT8205_CONTEXT);attr.EvtCleanupCallback=Cleanup;
 s=WdfDeviceCreate(&Init,&attr,&dev);if(!NT_SUCCESS(s))return s;c=Context(dev);
 s=WdfDeviceCreateSymbolicLink(dev,&link);if(!NT_SUCCESS(s))return s;
 WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue,WdfIoQueueDispatchSequential);queue.EvtIoDeviceControl=Ioctl;
 s=WdfIoQueueCreate(dev,&queue,WDF_NO_OBJECT_ATTRIBUTES,NULL);if(!NT_SUCCESS(s))return s;
 WDF_OBJECT_ATTRIBUTES_INIT(&tattr);tattr.ParentObject=dev;
 s=WdfSpinLockCreate(&tattr,&c->StatusLock);if(!NT_SUCCESS(s))return s;
 c->Status.Size=sizeof(c->Status);c->Status.Version=4;
 /* Estimated from the owner's 13-inch 16:10 specification, not measured. */
 if(!FocalTechTouchHidDescriptor(1200,1920,1750,2800,c->Descriptor,sizeof(c->Descriptor),&len))return STATUS_INVALID_PARAMETER;
 c->DescriptorLength=(USHORT)len;
 WDF_OBJECT_ATTRIBUTES_INIT(&tattr);tattr.ParentObject=dev;tattr.ExecutionLevel=WdfExecutionLevelPassive;
 WDF_TIMER_CONFIG_INIT(&timer,Poll);timer.AutomaticSerialization=FALSE;timer.TolerableDelay=0;timer.UseHighResolutionTimer=WdfTrue;
 s=WdfTimerCreate(&timer,&tattr,&c->Timer);
 if(!NT_SUCCESS(s)){timer.UseHighResolutionTimer=WdfFalse;s=WdfTimerCreate(&timer,&tattr,&c->Timer);}
 if(!NT_SUCCESS(s))return s;
 {
  WDF_WORKITEM_CONFIG wcfg;
  WDF_WORKITEM_CONFIG_INIT(&wcfg,PowerWork);wcfg.AutomaticSerialization=FALSE;
  WDF_OBJECT_ATTRIBUTES_INIT(&tattr);tattr.ParentObject=dev;
  s=WdfWorkItemCreate(&wcfg,&tattr,&c->PowerWork);
  if(!NT_SUCCESS(s))return s;
 }
 VHF_CONFIG_INIT(&vhf,WdfDeviceWdmGetDeviceObject(dev),c->DescriptorLength,c->Descriptor);
 vhf.VhfClientContext=c;vhf.EvtVhfAsyncOperationGetFeature=GetFeature;
 s=VhfCreate(&vhf,&c->Vhf);if(!NT_SUCCESS(s))return s;return VhfStart(c->Vhf);
}
NTSTATUS DriverEntry(PDRIVER_OBJECT Driver,PUNICODE_STRING Path){WDF_DRIVER_CONFIG config;WDF_DRIVER_CONFIG_INIT(&config,AddDevice);return WdfDriverCreate(Driver,Path,WDF_NO_OBJECT_ATTRIBUTES,&config,WDF_NO_HANDLE);}
