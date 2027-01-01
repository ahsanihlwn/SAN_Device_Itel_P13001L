/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 OVL register interpretation recovered from the supplied LK image:
 * lk-main.bin relative function 0x3e784 (layer setup), source SHA-256
 * 0ebcac6236ddceb840837a1b3351407ef3b0d79470047f8b324679492f923615.
 * This reads the selected device's current scanout. It neither programs a panel
 * nor assumes one supplier, framebuffer address, resolution or pitch.
 */
#include "BootInfo.h"

static void StageRect(const MTK_BOOT_INFO *Info, MTK_U32 X, MTK_U32 Y,
                      MTK_U32 Width, MTK_U32 Height) {
  MTK_U32 Row, Col;
  for (Row = Y; Row < Y + Height; ++Row) {
    volatile MTK_U32 *Pixels = (volatile MTK_U32 *)(MTK_UINTPTR)(
      Info->FrameBuffer + (MTK_U64)Row * Info->Stride);
    for (Col = X; Col < X + Width; ++Col) Pixels[Col] = 0xff000000U;
  }
}

static void StageDigit(const MTK_BOOT_INFO *Info, MTK_U32 Digit,
                       MTK_U32 X, MTK_U32 Y, MTK_U32 U) {
  static const MTK_U8 Segments[10] = {0x3f, 6, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 7, 0x7f, 0x6f};
  MTK_U32 Bits = Segments[Digit];
  if (Bits & 1) StageRect(Info, X + U, Y, 3 * U, U);
  if (Bits & 2) StageRect(Info, X + 4 * U, Y + U, U, 3 * U);
  if (Bits & 4) StageRect(Info, X + 4 * U, Y + 5 * U, U, 3 * U);
  if (Bits & 8) StageRect(Info, X + U, Y + 8 * U, 3 * U, U);
  if (Bits & 16) StageRect(Info, X, Y + 5 * U, U, 3 * U);
  if (Bits & 32) StageRect(Info, X, Y + U, U, 3 * U);
  if (Bits & 64) StageRect(Info, X + U, Y + 4 * U, 3 * U, U);
}

void MtkPaintBootStage(const MTK_BOOT_INFO *Info, MTK_U32 Stage) {
  MTK_U64 Base, Size, End, I;
  MTK_U32 Color, U;
  int InMemory = 0;
  volatile MTK_U32 *Pixels;
  if (!Info || Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION || Info->Size != sizeof(*Info) ||
      Info->MemoryCount > MTK_MAX_RANGES || Info->ReservedCount > MTK_MAX_RANGES ||
      !Info->PanelFound || Stage > 99) return;
  Base = Info->FrameBuffer; Size = Info->FrameBufferSize; End = Base + Size;
  if ((Base & 3) || (Size & 3) || !Size || Size > 0x8000000ULL ||
      Base < 0x40000000ULL || End <= Base || End > 0x240000000ULL ||
      MtkRangesOverlap(Base, Size, Info->FdtAddress, Info->FdtSize) ||
      MtkRangesOverlap(Base, Size, 0x52000000ULL, 0x8000000ULL)) return;
  for (I = 0; I < Info->MemoryCount; ++I)
    if (Base >= Info->Memory[I].Base &&
        End <= Info->Memory[I].Base + Info->Memory[I].Size) InMemory = 1;
  if (!InMemory) return;
  for (I = 0; I < Info->ReservedCount; ++I) {
    MTK_U64 RBase = Info->Reserved[I].Base, RSize = Info->Reserved[I].Size;
    if (MtkRangesOverlap(Base, Size, RBase, RSize) &&
        !(RBase <= Base && RBase + RSize >= End)) return;
  }
  Color = 0xffeeeeeeU;
  if (!Info->DisplayReady) {
    switch (Stage) {
    case 1: Color = 0xff00ff00U; break;
    case 2: Color = 0xffffff00U; break;
    case 3: Color = 0xff00ffffU; break;
    case 4: Color = 0xffff00ffU; break;
    default: Color = 0xffff0000U; break;
    }
  } else {
    if ((Info->Stride & 3) || !Info->Width || !Info->Height ||
        Info->Width > Info->Stride / 4 ||
        (MTK_U64)Info->Stride * Info->Height > Size) return;
    Size = (MTK_U64)Info->Stride * Info->Height;
    End = Base + Size;
  }
  Pixels = (volatile MTK_U32 *)(MTK_UINTPTR)Base;
  for (I = 0; I < Size / 4; ++I) Pixels[I] = Color;
  if (Info->DisplayReady) {
    U = Info->Width / 16;
    if (U > Info->Height / 12) U = Info->Height / 12;
    if (U > 64) U = 64;
    if (U) {
      StageDigit(Info, Stage / 10, Info->Width / 2 - 6 * U, Info->Height / 8, U);
      StageDigit(Info, Stage % 10, Info->Width / 2 + U, Info->Height / 8, U);
    }
  }
#if defined(__aarch64__)
  {
    MTK_U64 Type, Line;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(Type));
    Line = 4ULL << ((Type >> 16) & 15);
    for (I = Base & ~(Line - 1); I < End; I += Line)
      __asm__ volatile("dc cvac, %0" :: "r"(I) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
  }
#endif
}

MTK_BOOT_STATUS MtkInheritScanout(MTK_BOOT_INFO *Info, MTK_READ32 Read32, void *Context) {
  MTK_U64 Controller, Layer, Address, End, Used;
  MTK_U32 Index, Layers, Enabled, Roi, Control, Size, Offset, Pitch, Buffer;
  MTK_U32 Width, Height, Format;
  int L;
  if (!Info || !Read32 || Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION || Info->Size != sizeof(*Info))
    return MtkBootInvalidDisplay;
  if (Info->DisplayReady) return MtkBootSuccess;
  if (!Info->PanelFound || !Info->FrameBufferSize || Info->FrameBuffer < 0x40000000ULL ||
      Info->FrameBuffer > 0xffffffffULL ||
      Info->FrameBufferSize > 0x100000000ULL - Info->FrameBuffer)
    return MtkBootInvalidDisplay;
  End = Info->FrameBuffer + Info->FrameBufferSize;
  /* OVL0 is the final compositing block; OVL0_2L is the fallback for a direct
     two-layer route. Only accept a full-screen, untransformed memory layer. */
  for (Index = 0; Index < 2; ++Index) {
    Controller = Index == 0 ? 0x14005000 : 0x14006000;
    Layers = Index == 0 ? 4 : 2;
    if (!(Read32(Controller + 0x0c, Context) & 1)) continue;
    Enabled = Read32(Controller + 0x2c, Context);
    Roi = Read32(Controller + 0x20, Context);
    Width = Roi & 0xfff; Height = (Roi >> 16) & 0xfff;
    if (!Width || !Height) continue;
    for (L = (int)Layers - 1; L >= 0; --L) {
      if (!(Enabled & (1U << L))) continue;
      Layer = Controller + (MTK_U32)L * 0x20;
      Control = Read32(Layer + 0x30, Context);
      Size = Read32(Layer + 0x38, Context);
      Offset = Read32(Layer + 0x3c, Context);
      Pitch = Read32(Layer + 0x44, Context) & 0xffff;
      Buffer = Read32(Layer + 0xf40, Context);
      /* MTK format code 2 is DRM XRGB/ARGB8888 (little-endian B,G,R,A),
         with byte-swap selecting XBGR/ABGR8888. Code 3 has alpha in the
         low byte and cannot use our standard GOP byte layout. Names in the
         hardware enum do not describe the byte order in CPU memory. */
      if (((Control >> 12) & 15) != 2 || (Control & 0x600) ||
          ((Control >> 28) & 3) || Offset ||
          (Size & 0xffff) != Width || (Size >> 16) != Height ||
          Pitch % 4 || Pitch < Width * 4) continue;
      Address = Buffer;
      Used = (MTK_U64)Pitch * Height;
      if (Address < Info->FrameBuffer || Address >= End || Used > End - Address) continue;
      /* Reject a changing configuration instead of combining two frames. */
      if (Read32(Layer + 0xf40, Context) != Buffer ||
          Read32(Layer + 0x30, Context) != Control ||
          Read32(Layer + 0x38, Context) != Size ||
          (Read32(Layer + 0x44, Context) & 0xffff) != Pitch ||
          Read32(Controller + 0x2c, Context) != Enabled) continue;
      Format = (Control & 0x01000000) ? MTK_PIXEL_RGBX : MTK_PIXEL_BGRX;
      Info->FrameBuffer = Address;
      Info->FrameBufferSize = End - Address;
      Info->Width = Width; Info->Height = Height; Info->Stride = Pitch;
      Info->PixelFormat = Format; Info->DisplayReady = 1;
      return MtkBootSuccess;
    }
  }
  return MtkBootInvalidDisplay;
}
