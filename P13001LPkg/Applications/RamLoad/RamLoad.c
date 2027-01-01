/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Receive a checked disk image into newly allocated RAM, then register it with
 * the existing RamDisk protocol. Never opens or writes a physical block device.
 */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/RamDisk.h>
#include "UsbConsoleRaw.h"
#include "RamWire.h"
#include "RamDiskCheck.h"
#ifdef MTK_RAM_MEDIA
#include <Library/CacheMaintenanceLib.h>
#include "MediaHandoff.h"
#endif

STATIC EFI_STATUS Exact(P13001L_USB_RAW *Raw,VOID *Buffer,UINTN Length) {
  UINTN N;UINT64 Start=GetPerformanceCounter();
  while (Length) {
    N=Raw->Read(Buffer,Length);
    if (N) {Buffer=(UINT8 *)Buffer+N;Length-=N;Start=GetPerformanceCounter();}
    else {
      if (!Raw->Connected()) return EFI_ABORTED;
      if (GetTimeInNanoSecond(GetPerformanceCounter()-Start)>10000000000ULL) return EFI_TIMEOUT;
      gBS->Stall(50);
    }
  }
  return EFI_SUCCESS;
}
STATIC VOID Ack(P13001L_USB_RAW *Raw,UINT32 Seq,EFI_STATUS Status) {
  CHAR8 Line[96];UINTN N=AsciiSPrint(Line,sizeof(Line),"RAMACK %u %lx\r\n",Seq,(UINT64)Status);
  Raw->Write(Line,N);
}

EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_GUID Guid=P13001L_USB_RAW_GUID;
  P13001L_USB_RAW *Raw;EFI_RAM_DISK_PROTOCOL *RamDisk;
  EFI_DEVICE_PATH_PROTOCOL *Path=NULL;
  EFI_PHYSICAL_ADDRESS Memory=0;UINTN Pages=0;
  UINT8 Header[32],*Data;RAM_FRAME F;UINT32 Seq=0,Crc,ExpectedCrc;
  UINT64 Size=0,Position=0;EFI_STATUS Status;BOOLEAN Registered=FALSE;
  (VOID)Image;(VOID)Table;
  Status=gBS->LocateProtocol(&Guid,NULL,(VOID **)&Raw);
  if (EFI_ERROR(Status) || Raw->Version!=1 || Raw->Size!=sizeof(*Raw)) return EFI_UNSUPPORTED;
  Status=gBS->LocateProtocol(&gEfiRamDiskProtocolGuid,NULL,(VOID **)&RamDisk);
  if (EFI_ERROR(Status)) return Status;
#ifdef MTK_RAM_MEDIA
  Status=P13MediaPreflight();if(EFI_ERROR(Status)) return Status;
#endif
  Status=Raw->Acquire();if (EFI_ERROR(Status)) return Status;
#ifdef MTK_RAM_MEDIA
  {STATIC CONST CHAR8 Ready[]="RAMSOURCE READY 1 MAX 16384 LIMIT 5368709120\r\n";Raw->Write(Ready,sizeof(Ready)-1);}
#else
  {STATIC CONST CHAR8 Ready[]="RAMLOAD READY 1 MAX 16384\r\n";Raw->Write(Ready,sizeof(Ready)-1);}
#endif
  Status=Exact(Raw,Header,sizeof(Header));if (EFI_ERROR(Status)) goto Done;
  if (!RamDecode(Header,0,&F) || F.Type!=1 || F.Length!=0 || F.Offset<65536 ||
      F.Offset>RAM_MAX_IMAGE || F.Offset%512) {Status=EFI_INVALID_PARAMETER;goto Done;}
  Size=F.Offset;ExpectedCrc=F.Crc;Pages=EFI_SIZE_TO_PAGES((UINTN)Size);
#ifdef MTK_RAM_MEDIA
  Status=P13MediaAllocate(Pages,&Memory);
  if(!EFI_ERROR(Status) && (Memory<0x100000000ULL || Size>0x240000000ULL-Memory)) {
    gBS->FreePages(Memory,Pages);Memory=0;Status=EFI_OUT_OF_RESOURCES;
  }
#else
  Status=gBS->AllocatePages(AllocateAnyPages,EfiReservedMemoryType,Pages,&Memory);
#endif
  if (EFI_ERROR(Status)) goto Done;
  Data=(VOID *)(UINTN)Memory;ZeroMem(Data,(UINTN)Size);
  Ack(Raw,0,EFI_SUCCESS);Seq=1;
  for (;;) {
    Status=Exact(Raw,Header,sizeof(Header));if (EFI_ERROR(Status)) goto Done;
    if (!RamDecode(Header,Seq,&F)) {Status=EFI_COMPROMISED_DATA;goto Done;}
    if (F.Type==5) {Status=EFI_ABORTED;goto Done;}
    if (F.Type==4) {
      if (F.Offset!=Position || Position!=Size || F.Length!=0 || F.Crc!=ExpectedCrc) {Status=EFI_INVALID_PARAMETER;goto Done;}
      break;
    }
    if (!RamDataRange(&F,Position,Size)) {Status=EFI_INVALID_PARAMETER;goto Done;}
    if (F.Type==2) {
      Status=Exact(Raw,Data+(UINTN)Position,F.Length);if (EFI_ERROR(Status)) goto Done;
      Status=gBS->CalculateCrc32(Data+(UINTN)Position,F.Length,&Crc);
      if (EFI_ERROR(Status) || Crc!=F.Crc) {Status=EFI_CRC_ERROR;goto Done;}
    } else if (F.Crc!=0) {Status=EFI_INVALID_PARAMETER;goto Done;}
    Position+=F.Length;Ack(Raw,Seq,EFI_SUCCESS);++Seq;
  }
  Status=gBS->CalculateCrc32(Data,(UINTN)Size,&Crc);
  if (EFI_ERROR(Status) || Crc!=ExpectedCrc) {Status=EFI_CRC_ERROR;goto Done;}
  if (!P13RamDiskCheck(Data,Size)) {Status=EFI_UNSUPPORTED;goto Done;}
#ifdef MTK_RAM_MEDIA
  // Windows maps the reserved source uncached. Commit all cached writes before
  // publishing it, so the source does not depend on firmware cache residency.
  WriteBackDataCacheRange(Data,(UINTN)Size);
#endif
  Status=RamDisk->Register(Memory,Size,&gEfiVirtualDiskGuid,NULL,&Path);
  if (EFI_ERROR(Status)) goto Done;
#ifdef MTK_RAM_MEDIA
  Status=P13MediaPublish(Data,Size,Memory,Crc);
  if(EFI_ERROR(Status)) {
    // Retain backing pages if a connected controller cannot be unregistered.
    if(EFI_ERROR(RamDisk->Unregister(Path))) Registered=TRUE;
    goto Done;
  }
#endif
  Registered=TRUE;
  // The platform's RamDiskRegister already connects the new controller.
  // Connecting it a second time can return NOT_FOUND because no new driver
  // remains to start; that is not a registration failure.
Done:
  if (Raw->Connected()) Ack(Raw,Seq,Status);
  Raw->Release(!EFI_ERROR(Status));
  if (!Registered && Memory) gBS->FreePages(Memory,Pages);
  if (!EFI_ERROR(Status)) Print(L"RAMLOAD COMPLETE: %lu bytes at %lx; memory-backed disk mounted.\r\n",Size,Memory);
  else Print(L"RAMLOAD stopped: %r; physical storage was not written.\r\n",Status);
  // Successful backing pages intentionally remain reserved until reboot.
  return Status;
}
