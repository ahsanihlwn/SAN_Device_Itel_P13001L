/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "RotateBlit.h"
#include "BootLayout.h"
#ifdef MTK_ROTATE_EDK2
#include <Library/CacheMaintenanceLib.h>
#endif

int MtkSurfaceMove(MTK_U32 *Surface, MTK_U64 Pixels,
                   MTK_U32 SurfaceWidth, MTK_U32 SurfaceHeight, MTK_U32 Pitch,
                   MTK_U32 SourceX, MTK_U32 SourceY, MTK_U32 DestX, MTK_U32 DestY,
                   MTK_U32 Width, MTK_U32 Height) {
  MTK_U32 R, C, Row, Col;
  if (!Surface || ((MTK_UINTPTR)Surface & 3) || !SurfaceWidth || !SurfaceHeight ||
      SurfaceWidth > 4095 || SurfaceHeight > 4095 || Pitch < SurfaceWidth ||
      Pixels < (MTK_U64)Pitch * SurfaceHeight || !Width || !Height ||
      SourceX >= SurfaceWidth || DestX >= SurfaceWidth || SourceY >= SurfaceHeight || DestY >= SurfaceHeight ||
      Width > SurfaceWidth - SourceX || Width > SurfaceWidth - DestX ||
      Height > SurfaceHeight - SourceY || Height > SurfaceHeight - DestY) return 0;
  for (R = 0; R < Height; ++R) {
    Row = DestY > SourceY ? Height - 1 - R : R;
    for (C = 0; C < Width; ++C) {
      Col = DestX > SourceX ? Width - 1 - C : C;
      Surface[(MTK_U64)(DestY + Row) * Pitch + DestX + Col] =
        Surface[(MTK_U64)(SourceY + Row) * Pitch + SourceX + Col];
    }
  }
  return 1;
}

int MtkPresentLandscape(const MTK_BOOT_INFO *Info, const MTK_U32 *Surface,
                        MTK_U64 SurfacePixels, MTK_U32 X, MTK_U32 Y,
                        MTK_U32 Width, MTK_U32 Height) {
  MTK_U32 Col, Row;
  MTK_U64 Used, End;
  if (!Info || !Surface || Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION || Info->Size != sizeof(*Info) ||
      !Info->DisplayReady || !Info->Width || !Info->Height ||
      Info->Width > 4095 || Info->Height > 4095 ||
      (Info->PixelFormat != MTK_PIXEL_BGRX && Info->PixelFormat != MTK_PIXEL_RGBX) ||
      (Info->Stride & 3) || Info->Width > Info->Stride / 4 ||
      (Info->FrameBuffer & 3) || ((MTK_UINTPTR)Surface & 3)) return 0;
  Used = (MTK_U64)Info->Stride * Info->Height;
  End = Info->FrameBuffer + Used;
  if (Info->FrameBuffer < 0x40000000ULL || End <= Info->FrameBuffer ||
      End > 0x240000000ULL || Used > Info->FrameBufferSize ||
      SurfacePixels < (MTK_U64)Info->Width * Info->Height ||
      !Width || !Height || X >= Info->Height || Y >= Info->Width ||
      Width > Info->Height - X || Height > Info->Width - Y) return 0;
  if (Info->FrameBuffer < P13001L_FD_BASE + P13001L_WINDOW_SIZE && End > P13001L_FD_BASE) return 0;
  if (Info->FdtSize && Info->FdtAddress + Info->FdtSize > Info->FdtAddress &&
      Info->FrameBuffer < Info->FdtAddress + Info->FdtSize && End > Info->FdtAddress) return 0;
  /* A logical column becomes a physical row; write contiguous scanout spans. */
  for (Col = 0; Col < Width; ++Col) {
    MTK_U64 Address = Info->FrameBuffer + (MTK_U64)(X + Col) * Info->Stride +
                      (Info->Width - Y - Height) * 4;
    volatile MTK_U32 *Pixels = (volatile MTK_U32 *)(MTK_UINTPTR)Address;
    for (Row = 0; Row < Height; ++Row)
      Pixels[Row] = Surface[(MTK_U64)(Y + Height - 1 - Row) * Info->Height + X + Col] | 0xff000000;
#ifdef MTK_ROTATE_EDK2
    WriteBackDataCacheRange((VOID *)(UINTN)Address, (UINTN)Height * 4);
#endif
  }
  return 1;
}
