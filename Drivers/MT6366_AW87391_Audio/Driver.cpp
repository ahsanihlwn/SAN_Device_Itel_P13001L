/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Windows 11 ARM64 PortCls Audio Adapter Driver for MediaTek MT6789 Platform
 * (MediaTek MT6789 AFE + MT6366 + dual AW87559 quad speakers, ACPI\SANI0008).
 */
#include <initguid.h>
#include "MtkAudioAdapter.h"

/* Force a PE relocation entry for ARM64 kernel image integrity */
extern "C" DRIVER_INITIALIZE DriverEntry;
static PVOID volatile gMtkAw87391AudRelocAnchor = (PVOID)DriverEntry;

static PDEVICE_OBJECT gCtlDevice = NULL;
static PDRIVER_DISPATCH gOrigCreate = NULL;
static PDRIVER_DISPATCH gOrigClose = NULL;
static PDRIVER_DISPATCH gOrigDevCtl = NULL;
static PDRIVER_UNLOAD gOrigUnload = NULL;

/* ==================== Standalone Control Device (\Device\MtkAw87391AudioCtl) ==================== */

static NTSTATUS MtkAw87391AudioCtlCreateClose(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp) {
  if (DeviceObject != gCtlDevice) {
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    if (sp->MajorFunction == IRP_MJ_CREATE && gOrigCreate) return gOrigCreate(DeviceObject, Irp);
    if (sp->MajorFunction == IRP_MJ_CLOSE && gOrigClose) return gOrigClose(DeviceObject, Irp);
    return PcDispatchIrp(DeviceObject, Irp);
  }
  Irp->IoStatus.Status = STATUS_SUCCESS;
  Irp->IoStatus.Information = 0;
  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return STATUS_SUCCESS;
}

static NTSTATUS MtkAw87391AudioCtlDeviceControl(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp) {
  if (DeviceObject != gCtlDevice) {
    if (gOrigDevCtl) return gOrigDevCtl(DeviceObject, Irp);
    return PcDispatchIrp(DeviceObject, Irp);
  }

  PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
  ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
  ULONG inLen = sp->Parameters.DeviceIoControl.InputBufferLength;
  ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
  PVOID buf = Irp->AssociatedIrp.SystemBuffer;
  NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
  ULONG_PTR info = 0;

  CMtkAw87391AudioAdapter *adapter = NULL;
  KIRQL oldIrql;
  KeAcquireSpinLock(&gMtkAw87391AudioGlobalLock, &oldIrql);
  adapter = gMtkAw87391AudioAdapter;
  if (adapter) adapter->AddRef();
  KeReleaseSpinLock(&gMtkAw87391AudioGlobalLock, oldIrql);

  if (!adapter) {
    st = STATUS_DEVICE_NOT_READY;
  } else {
    switch (code) {
      case IOCTL_MTK_AUD_GET_TELEMETRY: {
        if (outLen < sizeof(MTK_AUD_TELEMETRY) || !buf) {
          st = STATUS_BUFFER_TOO_SMALL;
        } else {
          adapter->FillTelemetry((MTK_AUD_TELEMETRY *)buf);
          info = sizeof(MTK_AUD_TELEMETRY);
          st = STATUS_SUCCESS;
        }
        break;
      }
      case IOCTL_MTK_AUD_SINEGEN: {
        if (inLen < sizeof(MTK_AUD_SINEGEN_REQ) || !buf) {
          st = STATUS_BUFFER_TOO_SMALL;
        } else {
          MTK_AUD_SINEGEN_REQ *req = (MTK_AUD_SINEGEN_REQ *)buf;
          st = adapter->SetSineGen(req->Enable ? TRUE : FALSE);
        }
        break;
      }
      case IOCTL_MTK_AUD_SET_VOLUME: {
        if (inLen < sizeof(MTK_AUD_VOLUME_REQ) || !buf) {
          st = STATUS_BUFFER_TOO_SMALL;
        } else {
          MTK_AUD_VOLUME_REQ *req = (MTK_AUD_VOLUME_REQ *)buf;
          adapter->SetVolumeDb(req->VolumeDbFixed);
          adapter->SetMute(req->Muted ? TRUE : FALSE);
          st = STATUS_SUCCESS;
        }
        break;
      }
      case IOCTL_MTK_AUD_MIC_TEST: {
        if (outLen < sizeof(MTK_AUD_MIC_TEST_RESP) || !buf) {
          st = STATUS_BUFFER_TOO_SMALL;
        } else {
          MTK_AUD_MIC_TEST_REQ req = { 300u, MT6366_MIC_PGA_GAIN_18DB };
          if (inLen >= sizeof(MTK_AUD_MIC_TEST_REQ)) {
            RtlCopyMemory(&req, buf, sizeof(req));
          }
          st = adapter->RunMicHardwareTest(&req, (MTK_AUD_MIC_TEST_RESP *)buf);
          if (NT_SUCCESS(st)) {
            info = sizeof(MTK_AUD_MIC_TEST_RESP);
          }
        }
        break;
      }
      case IOCTL_MTK_AUD_I2C6_AW35615_XFER: {
        if (Irp->RequestorMode != KernelMode) {
          st = STATUS_ACCESS_DENIED;
        } else if (inLen < sizeof(MTK_AUD_AW35615_REQ) || outLen < sizeof(MTK_AUD_AW35615_RESP) || !buf) {
          st = STATUS_BUFFER_TOO_SMALL;
        } else {
          MTK_AUD_AW35615_REQ req;
          MTK_AUD_AW35615_RESP resp;
          RtlCopyMemory(&req, buf, sizeof(req));
          st = adapter->TransferAw35615I2c6(&req, &resp);
          RtlCopyMemory(buf, &resp, sizeof(resp));
          info = sizeof(resp);
        }
        break;
      }
      default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    adapter->Release();
  }

  Irp->IoStatus.Status = st;
  Irp->IoStatus.Information = info;
  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return st;
}

static VOID MtkAw87391AudioDriverUnload(_In_ PDRIVER_OBJECT DriverObject) {
  if (gCtlDevice) {
    UNICODE_STRING dosName;
    RtlInitUnicodeString(&dosName, MTK_AUD_DOS_DEVICE_NAME);
    IoDeleteSymbolicLink(&dosName);
    IoDeleteDevice(gCtlDevice);
    gCtlDevice = NULL;
  }
  if (gOrigUnload) {
    gOrigUnload(DriverObject);
  }
}

/* ==================== PortCls StartDevice / AddDevice ==================== */

static NTSTATUS MtkAw87391AudioStartDevice(_In_ PDEVICE_OBJECT DeviceObject,
                                    _In_ PIRP Irp,
                                    _In_ PRESOURCELIST ResourceList) {
  UNREFERENCED_PARAMETER(Irp);
  NTSTATUS st;
  CMtkAw87391AudioAdapter *adapter = NULL;
  PPORT wavePort = NULL, topoPort = NULL;
  PUNKNOWN waveMini = NULL, topoMini = NULL;

  adapter = new (NonPagedPoolNx, MTK_AUDIO_POOL_TAG) CMtkAw87391AudioAdapter(NULL);
  if (!adapter) return STATUS_INSUFFICIENT_RESOURCES;
  adapter->AddRef();

  st = adapter->StartHardware(DeviceObject, ResourceList);
  if (!NT_SUCCESS(st)) goto Cleanup;

  /* Register adapter power management (D0/D3) */
  st = PcRegisterAdapterPowerManagement(PUNKNOWN(PADAPTERPOWERMANAGEMENT(adapter)), DeviceObject);
  if (!NT_SUCCESS(st)) goto Cleanup;

  /* 1. Create & register WaveRT subdevice */
  st = PcNewPort(&wavePort, CLSID_PortWaveRT);
  if (!NT_SUCCESS(st)) goto Cleanup;
  st = CreateMiniportWaveRT(&waveMini, NULL, NonPagedPoolNx, adapter);
  if (!NT_SUCCESS(st)) goto Cleanup;
  st = wavePort->Init(DeviceObject, Irp, waveMini, PUNKNOWN(PADAPTERPOWERMANAGEMENT(adapter)), ResourceList);
  if (!NT_SUCCESS(st)) goto Cleanup;
  st = PcRegisterSubdevice(DeviceObject, L"Wave", wavePort);
  if (!NT_SUCCESS(st)) goto Cleanup;

  /* 2. Create & register Topology subdevice */
  st = PcNewPort(&topoPort, CLSID_PortTopology);
  if (!NT_SUCCESS(st)) goto Cleanup;
  st = CreateMiniportTopology(&topoMini, NULL, NonPagedPoolNx, adapter);
  if (!NT_SUCCESS(st)) goto Cleanup;
  st = topoPort->Init(DeviceObject, Irp, topoMini, PUNKNOWN(PADAPTERPOWERMANAGEMENT(adapter)), ResourceList);
  if (!NT_SUCCESS(st)) goto Cleanup;
  st = PcRegisterSubdevice(DeviceObject, L"Topology", topoPort);
  if (!NT_SUCCESS(st)) goto Cleanup;

  /* 3. Connect Render: WaveRT Bridge Pin 1 -> Topology Input Pin 0 */
  st = PcRegisterPhysicalConnection(DeviceObject, wavePort, 1, topoPort, 0);
  if (!NT_SUCCESS(st)) goto Cleanup;

  /* 4. Connect Capture: Topology Bridge Out Pin 3 -> WaveRT Capture Bridge In Pin 3 */
  st = PcRegisterPhysicalConnection(DeviceObject, topoPort, 3, wavePort, 3);

Cleanup:
  if (topoMini) topoMini->Release();
  if (topoPort) topoPort->Release();
  if (waveMini) waveMini->Release();
  if (wavePort) wavePort->Release();
  if (!NT_SUCCESS(st) && adapter) {
    adapter->StopHardware();
  }
  if (adapter) adapter->Release();
  return st;
}

static NTSTATUS MtkAw87391AudioAddDevice(_In_ PDRIVER_OBJECT DriverObject,
                                  _In_ PDEVICE_OBJECT PhysicalDeviceObject) {
  return PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, MtkAw87391AudioStartDevice, 2, 0);
}

/* ==================== DriverEntry ==================== */

extern "C" NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject,
                                _In_ PUNICODE_STRING RegistryPath) {
  NTSTATUS st;
  if (gMtkAw87391AudRelocAnchor != (PVOID)DriverEntry) {
    return STATUS_IMAGE_CHECKSUM_MISMATCH;
  }

  KeInitializeSpinLock(&gMtkAw87391AudioGlobalLock);

  st = PcInitializeAdapterDriver(DriverObject, RegistryPath, MtkAw87391AudioAddDevice);
  if (!NT_SUCCESS(st)) return st;

  /* Create standalone diagnostic control device (\Device\MtkAw87391AudioCtl -> \DosDevices\MtkAw87391Audio)
   * without touching PortCls FDO device extension or KS dispatch. */
  {
    UNICODE_STRING ntName, dosName;
    RtlInitUnicodeString(&ntName, MTK_AUD_NT_DEVICE_NAME);
    RtlInitUnicodeString(&dosName, MTK_AUD_DOS_DEVICE_NAME);
    if (NT_SUCCESS(IoCreateDevice(DriverObject, 0, &ntName, FILE_DEVICE_MTK_AUD,
                                  FILE_DEVICE_SECURE_OPEN, FALSE, &gCtlDevice))) {
      gCtlDevice->Flags |= DO_BUFFERED_IO;
      gCtlDevice->Flags &= ~DO_DEVICE_INITIALIZING;
      if (NT_SUCCESS(IoCreateSymbolicLink(&dosName, &ntName))) {
        gOrigCreate = DriverObject->MajorFunction[IRP_MJ_CREATE];
        gOrigClose  = DriverObject->MajorFunction[IRP_MJ_CLOSE];
        gOrigDevCtl = DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL];
        gOrigUnload = DriverObject->DriverUnload;
        DriverObject->MajorFunction[IRP_MJ_CREATE] = MtkAw87391AudioCtlCreateClose;
        DriverObject->MajorFunction[IRP_MJ_CLOSE]  = MtkAw87391AudioCtlCreateClose;
        DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = MtkAw87391AudioCtlDeviceControl;
        DriverObject->DriverUnload = MtkAw87391AudioDriverUnload;
      } else {
        IoDeleteDevice(gCtlDevice);
        gCtlDevice = NULL;
      }
    }
  }

  return STATUS_SUCCESS;
}
