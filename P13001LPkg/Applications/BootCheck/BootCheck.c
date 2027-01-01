/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Guid/Fdt.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/GraphicsOutput.h>

STATIC EFI_STATUS CheckBlt(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop) {
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Saved[8], Seen[8];
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pattern[4] = {{0,0,255,0},{0,255,0,0},{255,0,0,0},{255,255,255,0}};
  EFI_STATUS Status, Restore;
  UINTN X, Y, I;
  if (!Gop->Mode || !Gop->Mode->Info || Gop->Mode->Info->HorizontalResolution < 4 ||
      Gop->Mode->Info->VerticalResolution < 2) return EFI_UNSUPPORTED;
  X = Gop->Mode->Info->HorizontalResolution - 4;
  Y = Gop->Mode->Info->VerticalResolution - 2;
  Status = Gop->Blt(Gop,Saved,EfiBltVideoToBltBuffer,X,Y,0,0,4,2,0);
  if (EFI_ERROR(Status)) return Status;
  Status = Gop->Blt(Gop,Pattern,EfiBltVideoFill,0,0,X,Y,4,2,0);
  if (!EFI_ERROR(Status)) Status = Gop->Blt(Gop,Pattern,EfiBltBufferToVideo,0,0,X,Y,2,2,0);
  if (!EFI_ERROR(Status)) Status = Gop->Blt(Gop,NULL,EfiBltVideoToVideo,X,Y,X+2,Y,2,2,0);
  if (!EFI_ERROR(Status)) Status = Gop->Blt(Gop,Seen,EfiBltVideoToBltBuffer,X,Y,0,0,4,2,0);
  if (!EFI_ERROR(Status)) {
    for (I = 0; I < 8; ++I) {
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Want = &Pattern[(I / 4) * 2 + I % 2];
      if (Seen[I].Red != Want->Red || Seen[I].Green != Want->Green || Seen[I].Blue != Want->Blue)
        Status = EFI_DEVICE_ERROR;
    }
  }
  Restore = Gop->Blt(Gop,Saved,EfiBltBufferToVideo,0,0,X,Y,4,2,0);
  return EFI_ERROR(Status) ? Status : Restore;
}

EFI_STATUS EFIAPI UefiMain(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  EFI_MEMORY_DESCRIPTOR *Map = NULL, *Entry;
  EFI_STATUS Status;
  EFI_STATUS BltStatus = EFI_SUCCESS;
  UINTN I, MapSize = 0, Key, DescriptorSize;
  UINT32 Version;
  UINT64 FreePages = 0;
  VOID *Fdt = NULL;
  Print(L"P13001L EFI application check\r\n");
  Print(L"Firmware: %s, UEFI %u.%u\r\n", SystemTable->FirmwareVendor,
        SystemTable->Hdr.Revision >> 16, SystemTable->Hdr.Revision & 0xffff);
  Status = EfiGetSystemConfigurationTable(&gFdtTableGuid, &Fdt);
  Print(L"LK device tree: %s\r\n", EFI_ERROR(Status) || Fdt == NULL ? L"missing" : L"published");
  Status = gBS->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  if (!EFI_ERROR(Status)) {
    Print(L"GOP: %u x %u, %u pixels per scanline\r\n", Gop->Mode->Info->HorizontalResolution,
          Gop->Mode->Info->VerticalResolution, Gop->Mode->Info->PixelsPerScanLine);
    Print(L"GOP access: %s\r\n",Gop->Mode->Info->PixelFormat == PixelBltOnly ? L"BLT only (software landscape)" : L"linear framebuffer");
    BltStatus = CheckBlt(Gop);
    Print(L"GOP BLT fill/copy/read: %s (%r)\r\n",EFI_ERROR(BltStatus) ? L"FAIL" : L"PASS",BltStatus);
  }
  else Print(L"GOP: unavailable; console may use UART\r\n");
  Status = gBS->GetMemoryMap(&MapSize, NULL, &Key, &DescriptorSize, &Version);
  if (Status != EFI_BUFFER_TOO_SMALL || DescriptorSize == 0) return EFI_DEVICE_ERROR;
  MapSize += 8 * DescriptorSize;
  Map = AllocatePool(MapSize);
  if (!Map) return EFI_OUT_OF_RESOURCES;
  Status = gBS->GetMemoryMap(&MapSize, Map, &Key, &DescriptorSize, &Version);
  if (!EFI_ERROR(Status)) {
    for (I = 0; I < MapSize; I += DescriptorSize) {
      Entry = (VOID *)((UINT8 *)Map + I);
      if (Entry->Type == EfiConventionalMemory) FreePages += Entry->NumberOfPages;
    }
    Print(L"Available conventional memory: %lu MiB\r\n", FreePages / 256);
  }
  FreePool(Map);
  Print(L"Returning to Shell. OS handoff has not been tested by this check.\r\n");
  return EFI_ERROR(Status) ? Status : BltStatus;
}
