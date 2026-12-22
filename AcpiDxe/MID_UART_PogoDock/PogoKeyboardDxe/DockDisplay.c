/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Bounded, allocation-free bring-up footer. It never calls console protocols
 * from the input timer and never changes any display-controller registers.
 */
#include "DockDisplay.h"
#include "BootLayout.h"
#ifdef MTK_DOCK_EDK2
#include <Library/CacheMaintenanceLib.h>
#endif
static const MTK_U8 Font[36][7] = {
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
 {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
 {14,17,17,15,1,1,14},{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},
 {14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},
 {31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
 {14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},
 {16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},
 {14,17,17,17,17,17,14},{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},
 {30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
 {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,27,17},
 {17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
};

int DockDrawStatus(const MTK_BOOT_INFO *Info, const char *A, const char *B, MTK_U32 Beat) {
  MTK_U32 I, X, Y, Row, Col, C, G, Scale, Length, YBase, N;
  MTK_U64 Base, Used, End;
  int Contained = 0;
  const char *Lines[2];
  if (!Info || !A || !B || Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION || Info->Size != sizeof(*Info) ||
      !Info->DisplayReady || Info->MemoryCount > MTK_MAX_RANGES ||
      (Info->PixelFormat != MTK_PIXEL_BGRX && Info->PixelFormat != MTK_PIXEL_RGBX) ||
      Info->Width < 320 || Info->Width > 4095 || Info->Height < 48 || Info->Height > 4095 ||
      (Info->Stride & 3) || Info->Width > Info->Stride / 4) return 0;
  Base = Info->FrameBuffer; Used = (MTK_U64)Info->Stride * Info->Height; End = Base + Used;
  if ((Base & 3) || Base < 0x40000000ULL || End <= Base || End > 0x240000000ULL ||
      Used > Info->FrameBufferSize) return 0;
  if (Base < MT6789_FD_BASE + MT6789_WINDOW_SIZE && End > MT6789_FD_BASE) return 0;
  if (Info->FdtSize && Info->FdtAddress + Info->FdtSize > Info->FdtAddress &&
      Base < Info->FdtAddress + Info->FdtSize && End > Info->FdtAddress) return 0;
  for (I = 0; I < Info->MemoryCount; ++I)
    if (Base >= Info->Memory[I].Base &&
        End <= Info->Memory[I].Base + Info->Memory[I].Size) Contained = 1;
  if (!Contained) return 0;
  Scale = Info->Width >= 640 ? 2 : 1;
  YBase = Info->Height - (18 * Scale);
  for (Y = YBase; Y < Info->Height; ++Y) {
    volatile MTK_U32 *P = (volatile MTK_U32 *)(MTK_UINTPTR)(Base + (MTK_U64)Y * Info->Stride);
    for (X = 0; X < Info->Width; ++X) P[X] = 0xffffffff;
  }
  Lines[0] = A; Lines[1] = B;
  for (N = 0; N < 2; ++N) {
    for (Length = 0; Length < 96 && Lines[N][Length]; ++Length) {}
    for (I = 0; I < Length; ++I) {
      if (16 + (I + 1) * 6 * Scale > Info->Width) break;
      C = (MTK_U8)Lines[N][I];
      if (C >= 'a' && C <= 'z') C -= 'a' - 'A';
      G = C >= '0' && C <= '9' ? C - '0' : C >= 'A' && C <= 'Z' ? C - 'A' + 10 : 36;
      if (G == 36) continue;
      for (Row = 0; Row < 7 * Scale; ++Row) {
        Y = YBase + N * 8 * Scale + Row;
        volatile MTK_U32 *P = (volatile MTK_U32 *)(MTK_UINTPTR)(Base + (MTK_U64)Y * Info->Stride);
        for (Col = 0; Col < 5 * Scale; ++Col)
          if (Font[G][Row / Scale] & (16U >> (Col / Scale))) P[16 + I * 6 * Scale + Col] = 0xff000000;
      }
    }
  }
  for (Y = YBase; Y < YBase + 7 * Scale; ++Y) {
    volatile MTK_U32 *P = (volatile MTK_U32 *)(MTK_UINTPTR)(Base + (MTK_U64)Y * Info->Stride);
    for (X = 1; X < 11; ++X) P[X] = Beat ? 0xff00ff00 : 0xff303030;
  }
#ifdef MTK_DOCK_EDK2
  WriteBackDataCacheRange((VOID *)(UINTN)(Base + (MTK_U64)YBase * Info->Stride),
                         (UINTN)((Info->Height - YBase) * Info->Stride));
#endif
  return 1;
}
