/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * One reserved RAM source per boot. ACPI protocol owns its installed copy.
 */
#include <Uefi.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "MediaHandoff.h"
#include "RamMedia.h"
STATIC EFI_GUID mMediaGuard={0x213df094,0x4aa4,0x4c2e,{0xa7,0xba,0x53,0x52,0x41,0x4d,0x33,0x01}};
EFI_STATUS P13MediaAllocate(UINTN Pages,EFI_PHYSICAL_ADDRESS *Memory) {
  EFI_MEMORY_DESCRIPTOR *Map,*D;EFI_STATUS S;UINTN Bytes=0,Key,Step,At;UINT32 Version;
  MTK_U64 Candidate,Best=0;
  if(!Memory || !Pages || Pages>0x140000000ULL/EFI_PAGE_SIZE) return EFI_INVALID_PARAMETER;
  *Memory=0;S=gBS->GetMemoryMap(&Bytes,NULL,&Key,&Step,&Version);
  if(S!=EFI_BUFFER_TOO_SMALL || !Step) return EFI_DEVICE_ERROR;
  Bytes+=8*Step;Map=AllocatePool(Bytes);if(!Map) return EFI_OUT_OF_RESOURCES;
  S=gBS->GetMemoryMap(&Bytes,Map,&Key,&Step,&Version);
  if(!EFI_ERROR(S)) {
    for(At=0;At+Step<=Bytes;At+=Step) {
      D=(VOID *)((UINT8 *)Map+At);
      if(D->Type==EfiConventionalMemory &&
         P13UpperCandidate(D->PhysicalStart,D->NumberOfPages,(UINT64)Pages*EFI_PAGE_SIZE,&Candidate) && Candidate>Best)
        Best=Candidate;
    }
  }
  FreePool(Map);if(EFI_ERROR(S)) return S;
  if(!Best) return EFI_OUT_OF_RESOURCES;
  // Explicit address avoids DXE's small-allocation memory-type bins below4GiB.
  *Memory=Best;S=gBS->AllocatePages(AllocateAddress,EfiReservedMemoryType,Pages,Memory);
  if(EFI_ERROR(S)) *Memory=0;
  return S;
}
EFI_STATUS P13MediaPreflight(VOID) {
  EFI_GUID DiagGuid=P13001L_PLATFORM_TABLES_GUID;
  P13001L_PLATFORM_TABLES_DIAG *Diag;VOID *Existing;EFI_ACPI_TABLE_PROTOCOL *Acpi;
  if(!EFI_ERROR(EfiGetSystemConfigurationTable(&mMediaGuard,&Existing))) return EFI_ALREADY_STARTED;
  if(EFI_ERROR(EfiGetSystemConfigurationTable(&DiagGuid,(VOID **)&Diag)) ||
     Diag->Version!=1 || Diag->Size!=sizeof(*Diag) || EFI_ERROR(Diag->Contract) ||
     EFI_ERROR(Diag->Acpi) || Diag->AcpiCount!=4) return EFI_UNSUPPORTED;
  return gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid,NULL,(VOID **)&Acpi);
}
EFI_STATUS P13MediaPublish(CONST UINT8 *Image,UINT64 Bytes,UINT64 Base,UINT32 Crc) {
  UINT8 Table[P13_RAM_MEDIA_TABLE_BYTES];VOID *Marker;UINTN Key;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;EFI_STATUS Status=P13MediaPreflight();
  if(EFI_ERROR(Status)) return Status;
  if(!P13BuildRamMediaTable(Image,Bytes,Base,Crc,Table)) return EFI_COMPROMISED_DATA;
  Marker=AllocateCopyPool(sizeof(Table),Table);if(!Marker) return EFI_OUT_OF_RESOURCES;
  Status=gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid,NULL,(VOID **)&Acpi);
  if(!EFI_ERROR(Status)) Status=Acpi->InstallAcpiTable(Acpi,Table,sizeof(Table),&Key);
  if(EFI_ERROR(Status)) {FreePool(Marker);return Status;}
  Status=gBS->InstallConfigurationTable(&mMediaGuard,Marker);
  if(EFI_ERROR(Status)) {Acpi->UninstallAcpiTable(Acpi,Key);FreePool(Marker);}
  return Status;
}
