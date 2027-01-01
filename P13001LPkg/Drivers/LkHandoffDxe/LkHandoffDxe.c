/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Guid/Fdt.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/FrameBufferBltLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/RamDisk.h>
#include "BootInfo.h"
#include "RotateBlit.h"
#include "NativeScanout.h"

extern EFI_GUID gP13001LBootInfoHobGuid;
extern EFI_GUID gP13001LRamDiskFileGuid;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL mGop;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE mMode;
STATIC EFI_GRAPHICS_OUTPUT_MODE_INFORMATION mModeInfo;
STATIC FRAME_BUFFER_CONFIGURE *mBlt;
STATIC CONST MTK_BOOT_INFO *mPhysical;
STATIC UINT32 *mSurface;
STATIC BOOLEAN mLandscape;
STATIC struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath = {
  {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, {sizeof(VENDOR_DEVICE_PATH), 0}},
   {0x67ed41da, 0xedf7, 0x4d03, {0xa7, 0x56, 0xd0, 0xc0, 0x1a, 0xbc, 0xab, 0xfe}}},
  {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {sizeof(EFI_DEVICE_PATH_PROTOCOL), 0}}
};

STATIC EFI_STATUS EFIAPI QueryMode(EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  UINT32 ModeNumber, UINTN *SizeOfInfo, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info) {
  if (ModeNumber || !SizeOfInfo || !Info) return EFI_INVALID_PARAMETER;
  *Info = AllocateCopyPool(sizeof(mModeInfo), &mModeInfo);
  if (!*Info) return EFI_OUT_OF_RESOURCES;
  *SizeOfInfo = sizeof(mModeInfo);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI SetMode(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, UINT32 ModeNumber) {
  /* Reuse LK scanout; a mode change would require the selected panel's driver. */
  return ModeNumber == 0 ? EFI_SUCCESS : EFI_UNSUPPORTED;
}

STATIC EFI_STATUS EFIAPI Blt(EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Buffer, EFI_GRAPHICS_OUTPUT_BLT_OPERATION Operation,
  UINTN SourceX, UINTN SourceY, UINTN DestX, UINTN DestY, UINTN Width, UINTN Height, UINTN Delta) {
  EFI_STATUS Status;
  EFI_TPL OldTpl;
  UINTN X, Y, Stride;
  UINT32 *Row;
  if (Operation >= EfiGraphicsOutputBltOperationMax || (Operation != EfiBltVideoToVideo && Buffer == NULL))
    return EFI_INVALID_PARAMETER;
  if (SourceX > MAX_UINT32 || SourceY > MAX_UINT32 || DestX > MAX_UINT32 || DestY > MAX_UINT32 ||
      Width > MAX_UINT32 || Height > MAX_UINT32) return EFI_INVALID_PARAMETER;
  OldTpl = gBS->RaiseTPL(TPL_NOTIFY);
  if (Operation == EfiBltVideoToVideo)
    Status = MtkSurfaceMove(mLandscape ? mSurface : (VOID *)(UINTN)mMode.FrameBufferBase,
      mLandscape ? (UINT64)mPhysical->Width * mPhysical->Height : mMode.FrameBufferSize / 4,
      mModeInfo.HorizontalResolution,mModeInfo.VerticalResolution,mModeInfo.PixelsPerScanLine,
      (UINT32)SourceX,(UINT32)SourceY,(UINT32)DestX,(UINT32)DestY,(UINT32)Width,(UINT32)Height) ? EFI_SUCCESS : EFI_INVALID_PARAMETER;
  else
    Status = FrameBufferBlt(mBlt, Buffer, Operation, SourceX, SourceY, DestX, DestY, Width, Height, Delta);
  if (mLandscape) {
    if (!EFI_ERROR(Status) && Operation != EfiBltVideoToBltBuffer &&
        !MtkPresentLandscape(mPhysical,mSurface,(UINT64)mPhysical->Width * mPhysical->Height,
                             (UINT32)DestX,(UINT32)DestY,(UINT32)Width,(UINT32)Height))
      Status = EFI_DEVICE_ERROR;
    gBS->RestoreTPL(OldTpl);
    return Status;
  }
  if (!EFI_ERROR(Status) && Operation != EfiBltVideoToBltBuffer) {
    Stride = mModeInfo.PixelsPerScanLine * sizeof(*Buffer);
    for (Y = 0; Y < Height; ++Y) {
      /* LK may leave per-pixel alpha enabled in OVL. GOP's reserved byte is
         not an alpha channel: make output opaque while preserving RGB. */
      Row = (VOID *)(UINTN)(mMode.FrameBufferBase + (DestY + Y) * Stride + DestX * sizeof(*Buffer));
      for (X = 0; X < Width; ++X) Row[X] |= 0xff000000;
      WriteBackDataCacheRange((VOID *)(UINTN)(mMode.FrameBufferBase +
        (DestY + Y) * Stride + DestX * sizeof(*Buffer)), Width * sizeof(*Buffer));
    }
  }
  gBS->RestoreTPL(OldTpl);
  return Status;
}

#ifdef MTK_WINDOWS_DIRECT_GOP
STATIC MTK_U32 ScanRead(MTK_U64 Address,VOID *Context) { (VOID)Context;return MmioRead32((UINTN)Address); }
STATIC VOID ScanWrite(MTK_U64 Address,MTK_U32 Value,VOID *Context) { (VOID)Context;MmioWrite32((UINTN)Address,Value); }
#endif

STATIC EFI_STATUS InstallDisplay(CONST MTK_BOOT_INFO *Info) {
  EFI_STATUS Status;
  EFI_HANDLE Handle = NULL;
  UINTN ConfigureSize = 0;
  UINTN SurfaceBytes;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION SurfaceInfo;
  if (!Info->DisplayReady) {
    DEBUG((DEBUG_WARN, "P13001L: no validated scanout geometry; serial console only\n"));
    return EFI_NOT_READY;
  }
  if (Info->Width == 0 || Info->Height == 0 || Info->Width > 4095 || Info->Height > 4095 || Info->Stride % 4 ||
      Info->Width > Info->Stride / 4 ||
      (UINT64)Info->Stride * Info->Height > Info->FrameBufferSize ||
      (Info->PixelFormat != MTK_PIXEL_BGRX && Info->PixelFormat != MTK_PIXEL_RGBX))
    return EFI_COMPROMISED_DATA;
  mPhysical = Info;
#ifdef MTK_WINDOWS_DIRECT_GOP
  /* Windows requires the native physical BGRX framebuffer, not PixelBltOnly.
     Do not invent a packed layout if LK selected a different pixel order. */
  if (Info->PixelFormat != MTK_PIXEL_BGRX || Info->Stride / 4 != Info->Width)
    return EFI_UNSUPPORTED;
  if (!MtkOpaqueScanout(Info,ScanRead,ScanWrite,NULL)) return EFI_UNSUPPORTED;
  mLandscape = FALSE;
#else
  mLandscape = Info->Width < Info->Height;
#endif
  mModeInfo.Version = 0;
  mModeInfo.HorizontalResolution = Info->Width;
  mModeInfo.VerticalResolution = Info->Height;
  mModeInfo.PixelsPerScanLine = Info->Stride / 4;
  mModeInfo.PixelFormat = Info->PixelFormat == MTK_PIXEL_BGRX ?
    PixelBlueGreenRedReserved8BitPerColor : PixelRedGreenBlueReserved8BitPerColor;
  SurfaceInfo = mModeInfo;
  if (mLandscape) {
    mModeInfo.HorizontalResolution = Info->Height;
    mModeInfo.VerticalResolution = Info->Width;
    mModeInfo.PixelsPerScanLine = Info->Height;
    /* Rotated VRAM is not a linear landscape framebuffer. Only advertise BLT
       access; the linear shadow is private and is presented after GOP blits. */
    mModeInfo.PixelFormat = PixelBltOnly;
    SurfaceInfo = mModeInfo;
    SurfaceInfo.PixelFormat = Info->PixelFormat == MTK_PIXEL_BGRX ?
      PixelBlueGreenRedReserved8BitPerColor : PixelRedGreenBlueReserved8BitPerColor;
    SurfaceBytes = (UINTN)Info->Width * Info->Height * sizeof(UINT32);
    mSurface = AllocateZeroPool(SurfaceBytes);
    if (!mSurface) return EFI_OUT_OF_RESOURCES;
  }
  mMode.MaxMode = 1;
  mMode.Mode = 0;
  mMode.Info = &mModeInfo;
  mMode.SizeOfInfo = sizeof(mModeInfo);
  mMode.FrameBufferBase = mLandscape ? 0 : Info->FrameBuffer;
  mMode.FrameBufferSize = mLandscape ? 0 : (UINTN)((UINT64)Info->Stride * Info->Height);
  mGop.QueryMode = QueryMode; mGop.SetMode = SetMode; mGop.Blt = Blt; mGop.Mode = &mMode;
  Status = FrameBufferBltConfigure(mLandscape ? mSurface : (VOID *)(UINTN)Info->FrameBuffer, &SurfaceInfo, NULL, &ConfigureSize);
  if (Status != RETURN_BUFFER_TOO_SMALL) { if (mSurface) FreePool(mSurface); mSurface = NULL; return EFI_UNSUPPORTED; }
  mBlt = AllocatePool(ConfigureSize);
  if (!mBlt) { if (mSurface) FreePool(mSurface); mSurface = NULL; return EFI_OUT_OF_RESOURCES; }
  Status = FrameBufferBltConfigure(mLandscape ? mSurface : (VOID *)(UINTN)Info->FrameBuffer, &SurfaceInfo, mBlt, &ConfigureSize);
  if (!EFI_ERROR(Status) && mLandscape &&
      !MtkPresentLandscape(Info,mSurface,(UINT64)Info->Width * Info->Height,0,0,Info->Height,Info->Width))
    Status = EFI_DEVICE_ERROR;
  if (!EFI_ERROR(Status))
    Status = gBS->InstallMultipleProtocolInterfaces(&Handle,
      &gEfiDevicePathProtocolGuid, &mPath, &gEfiGraphicsOutputProtocolGuid, &mGop, NULL);
  if (EFI_ERROR(Status)) { FreePool(mBlt); mBlt = NULL; if (mSurface) FreePool(mSurface); mSurface = NULL; }
  return Status;
}

EFI_STATUS EFIAPI LkHandoffEntry(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  VOID *Hob, *Disk;
  CONST MTK_BOOT_INFO *Info;
  EFI_RAM_DISK_PROTOCOL *RamDisk;
  EFI_DEVICE_PATH_PROTOCOL *DiskPath;
  UINTN DiskSize;
  EFI_STATUS Status;
  Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  MTK_BOOT_STAGE(Info, 12);
  Status = gBS->InstallConfigurationTable(&gFdtTableGuid, (VOID *)(UINTN)Info->FdtAddress);
  if (EFI_ERROR(Status)) return Status;
  Status = InstallDisplay(Info);
  DEBUG((DEBUG_INFO, "P13001L: inherited display %r\n", Status));
  Status = gBS->LocateProtocol(&gEfiRamDiskProtocolGuid, NULL, (VOID **)&RamDisk);
  if (EFI_ERROR(Status)) return Status;
  Status = GetSectionFromAnyFv(&gP13001LRamDiskFileGuid, EFI_SECTION_RAW, 0, &Disk, &DiskSize);
  if (EFI_ERROR(Status)) return Status;
  Status = RamDisk->Register((UINTN)Disk, DiskSize, &gEfiVirtualDiskGuid, NULL, &DiskPath);
  if (EFI_ERROR(Status)) FreePool(Disk);
  return Status;
}
