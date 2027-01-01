/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Allocation-free FDT handoff decoder shared by the pre-copy shim and SEC.
 * Only explicit firmware input is read; no memory scanning or hardware probing.
 */
#include "BootInfo.h"

#define FDT_MAGIC 0xd00dfeedU
#define MAX_DEPTH 32
#define MAX_U64 (~(MTK_U64)0)

typedef struct {
  MTK_U32 AddressCells;
  MTK_U32 SizeCells;
  MTK_U32 ParentAddressCells;
  MTK_U32 ParentSizeCells;
  MTK_U32 Role;
  MTK_U32 Disabled;
  const MTK_U8 *Reg;
  MTK_U32 RegSize;
  MTK_U32 SimpleFb;
  MTK_U32 Width;
  MTK_U32 Height;
  MTK_U32 Stride;
  MTK_U32 Format;
} NODE;

enum { RoleOther, RoleMemory, RoleChosen, RoleReservedRoot, RoleReserved };

static MTK_U32 Be32(const MTK_U8 *P) {
  return ((MTK_U32)P[0] << 24) | ((MTK_U32)P[1] << 16) |
         ((MTK_U32)P[2] << 8) | P[3];
}

static MTK_U64 Be64(const MTK_U8 *P) {
  return ((MTK_U64)Be32(P) << 32) | Be32(P + 4);
}

static MTK_U32 Le32(const MTK_U8 *P) {
  return ((MTK_U32)P[3] << 24) | ((MTK_U32)P[2] << 16) |
         ((MTK_U32)P[1] << 8) | P[0];
}

static void Clear(void *Buffer, MTK_U32 Size) {
  MTK_U8 *P = Buffer;
  while (Size-- != 0) *P++ = 0;
}

static int Equal(const char *A, const char *B) {
  while (*A && *A == *B) { ++A; ++B; }
  return *A == *B;
}

static int NameIs(const char *Name, const char *Base) {
  while (*Base && *Name == *Base) { ++Name; ++Base; }
  return *Base == 0 && (*Name == 0 || *Name == '@');
}

static int String(const MTK_U8 *Data, MTK_U32 Size, const char *Expected) {
  MTK_U32 I = 0;
  while (I < Size && Expected[I] && Data[I] == (MTK_U8)Expected[I]) ++I;
  return I < Size && Expected[I] == 0 && Data[I] == 0;
}

static int StringListHas(const MTK_U8 *Data, MTK_U32 Size, const char *Expected) {
  MTK_U32 I = 0, Start = 0;
  while (I < Size) {
    if (Data[I++] == 0) {
      if (String(Data + Start, I - Start, Expected)) return 1;
      Start = I;
    }
  }
  return 0;
}

static int CopyString(char *Out, MTK_U32 Capacity, const MTK_U8 *In, MTK_U32 Size) {
  MTK_U32 I;
  for (I = 0; I < Size && I < Capacity; ++I) {
    Out[I] = (char)In[I];
    if (In[I] == 0) return 1;
  }
  Out[0] = 0;
  return 0;
}

static int RangeValid(MTK_U64 Base, MTK_U64 Size) {
  return Size != 0 && Base <= MAX_U64 - Size;
}

int MtkRangesOverlap(MTK_U64 A, MTK_U64 As, MTK_U64 B, MTK_U64 Bs) {
  if (!RangeValid(A, As) || !RangeValid(B, Bs)) return 1;
  return A < B + Bs && B < A + As;
}

static MTK_BOOT_STATUS AddRange(MTK_MEMORY_RANGE *Ranges, MTK_U32 *Count,
                               MTK_U64 Base, MTK_U64 Size) {
  MTK_U32 I;
  if (!RangeValid(Base, Size)) return MtkBootInvalidRange;
  for (I = 0; I < *Count; ++I) {
    if (Ranges[I].Base == Base && Ranges[I].Size == Size) return MtkBootSuccess;
  }
  if (*Count >= MTK_MAX_RANGES) return MtkBootTooManyRanges;
  Ranges[*Count].Base = Base;
  Ranges[*Count].Size = Size;
  ++*Count;
  return MtkBootSuccess;
}

static MTK_BOOT_STATUS DecodeReg(const NODE *N, MTK_MEMORY_RANGE *Ranges,
                                 MTK_U32 *Count) {
  MTK_U32 Tuple, I, A = N->ParentAddressCells, S = N->ParentSizeCells;
  MTK_U64 Base, Size;
  MTK_BOOT_STATUS Status;
  if (!N->Reg) return MtkBootSuccess;
  if (A < 1 || A > 2 || S < 1 || S > 2) return MtkBootUnsupportedCells;
  Tuple = 4 * (A + S);
  if (N->RegSize == 0 || N->RegSize % Tuple != 0) return MtkBootInvalidFdt;
  for (I = 0; I < N->RegSize; I += Tuple) {
    Base = A == 2 ? Be64(N->Reg + I) : Be32(N->Reg + I);
    Size = S == 2 ? Be64(N->Reg + I + 4 * A) : Be32(N->Reg + I + 4 * A);
    Status = AddRange(Ranges, Count, Base, Size);
    if (Status != MtkBootSuccess) return Status;
  }
  return MtkBootSuccess;
}

static MTK_BOOT_STATUS FinishNode(NODE *N, MTK_BOOT_INFO *Info) {
  MTK_MEMORY_RANGE Ranges[2];
  MTK_U32 Count = 0;
  MTK_BOOT_STATUS Status;
  if (N->Disabled) return MtkBootSuccess;
  if (N->Role == RoleMemory)
    return DecodeReg(N, Info->Memory, &Info->MemoryCount);
  if (N->Role == RoleReserved)
    return DecodeReg(N, Info->Reserved, &Info->ReservedCount);
  if (!N->SimpleFb) return MtkBootSuccess;
  /* A framebuffer binding has exactly one region. Decode using the same bounds
     as all other reg properties, with a full-sized temporary for admission. */
  if (!N->Reg || N->RegSize != 4 * (N->ParentAddressCells + N->ParentSizeCells))
    return MtkBootInvalidDisplay;
  Status = DecodeReg(N, Ranges, &Count);
  if (Status != MtkBootSuccess) return Status;
  if (Count != 1 || !N->Width || !N->Height || !N->Format ||
      N->Stride % 4 || N->Width > N->Stride / 4 ||
      (MTK_U64)N->Stride * N->Height > Ranges[0].Size)
    return MtkBootInvalidDisplay;
  if (Info->DisplayReady) return MtkBootInvalidDisplay;
  Info->FrameBuffer = Ranges[0].Base;
  Info->FrameBufferSize = Ranges[0].Size;
  Info->Width = N->Width;
  Info->Height = N->Height;
  Info->Stride = N->Stride;
  Info->PixelFormat = N->Format;
  Info->DisplayReady = 1;
  return MtkBootSuccess;
}

MTK_BOOT_STATUS MtkParseBootFdt(const void *Fdt, MTK_U32 AvailableBytes,
                               MTK_BOOT_INFO *Info) {
  const MTK_U8 *B = Fdt, *Strings, *P, *End, *Value, *BootArgs = 0;
  MTK_U32 BootArgsSize = 0;
  MTK_U32 Total, OffStruct, StructSize, OffStrings, StringsSize, OffReserve;
  MTK_U32 Pos, Token, Length, NameOffset, Depth = 0, SeenRoot = 0, Ended = 0;
  MTK_U32 HaveVideoTag = 0, FbHigh = 0, FbLow = 0, HaveFbHigh = 0, HaveFbLow = 0;
  MTK_U32 SupportedPlatform = 0;
  MTK_U64 TagBuffer = 0, TagSize = 0;
  MTK_U64 InitrdStart = 0, InitrdEnd = 0;
  MTK_U32 HaveInitrdStart = 0, HaveInitrdEnd = 0;
  const char *Name;
  NODE Nodes[MAX_DEPTH], *N;
  MTK_BOOT_STATUS Status;
  MTK_U64 Address, Size;
  if (!Info) return MtkBootInvalidFdt;
  Clear(Info, sizeof(*Info));
  if (!B || AvailableBytes < 40 || Be32(B) != FDT_MAGIC) return MtkBootInvalidFdt;
  Total = Be32(B + 4); OffStruct = Be32(B + 8); OffStrings = Be32(B + 12);
  OffReserve = Be32(B + 16); StringsSize = Be32(B + 32);
  if (Be32(B + 20) != 17 || Be32(B + 24) > 17) return MtkBootInvalidFdt;
  StructSize = Be32(B + 36);
  if (Total < 40 || Total > AvailableBytes || Total > MTK_MAX_FDT_SIZE ||
      OffStruct < 40 || OffStrings < 40 || OffReserve < 40 || OffStruct % 4 ||
      OffReserve % 8 || OffStruct > Total || StructSize > Total - OffStruct ||
      OffStrings > Total || StringsSize > Total - OffStrings ||
      OffReserve > Total - 16 || StructSize < 12 || StringsSize == 0 ||
      MtkRangesOverlap(OffStruct, StructSize, OffStrings, StringsSize))
    return MtkBootInvalidFdt;
  Strings = B + OffStrings;
  Pos = OffReserve;
  for (;;) {
    if (Pos > Total - 16 ||
        MtkRangesOverlap(Pos, 16, OffStruct, StructSize) ||
        MtkRangesOverlap(Pos, 16, OffStrings, StringsSize)) return MtkBootInvalidFdt;
    Address = Be64(B + Pos); Size = Be64(B + Pos + 8); Pos += 16;
    if (Address == 0 && Size == 0) break;
    Status = AddRange(Info->Reserved, &Info->ReservedCount, Address, Size);
    if (Status != MtkBootSuccess) return Status;
  }
  P = B + OffStruct; End = P + StructSize;
  while (P < End) {
    if ((MTK_U64)(End - P) < 4) return MtkBootInvalidFdt;
    Token = Be32(P); P += 4;
    if (Token == 1) {
      if (Depth >= MAX_DEPTH || (Depth == 0 && SeenRoot)) return MtkBootInvalidFdt;
      Name = (const char *)P;
      while (P < End && *P) ++P;
      if (P == End) return MtkBootInvalidFdt;
      ++P;
      Pos = ((MTK_U32)(P - B) + 3) & ~3U;
      if (Pos > OffStruct + StructSize) return MtkBootInvalidFdt;
      P = B + Pos;
      N = &Nodes[Depth]; Clear(N, sizeof(*N));
      N->ParentAddressCells = Depth ? Nodes[Depth - 1].AddressCells : 2;
      N->ParentSizeCells = Depth ? Nodes[Depth - 1].SizeCells : 1;
      N->AddressCells = 2; N->SizeCells = 1;
      N->Disabled = Depth ? Nodes[Depth - 1].Disabled : 0;
      if (Depth == 0) { if (*Name) return MtkBootInvalidFdt; SeenRoot = 1; }
      if (Depth == 1) {
        if (NameIs(Name, "memory")) N->Role = RoleMemory;
        if (Equal(Name, "chosen")) N->Role = RoleChosen;
        if (Equal(Name, "reserved-memory")) N->Role = RoleReservedRoot;
      }
      if (Depth == 2 && Nodes[1].Role == RoleReservedRoot) N->Role = RoleReserved;
      ++Depth;
    } else if (Token == 2) {
      if (Depth == 0) return MtkBootInvalidFdt;
      N = &Nodes[--Depth];
      Status = FinishNode(N, Info);
      if (Status != MtkBootSuccess) return Status;
    } else if (Token == 3) {
      if (!Depth || (MTK_U64)(End - P) < 8) return MtkBootInvalidFdt;
      Length = Be32(P); NameOffset = Be32(P + 4); P += 8;
      if (Length > (MTK_U64)(End - P) || NameOffset >= StringsSize)
        return MtkBootInvalidFdt;
      Name = (const char *)(Strings + NameOffset);
      for (Pos = NameOffset; Pos < StringsSize && Strings[Pos]; ++Pos) {}
      if (Pos == StringsSize) return MtkBootInvalidFdt;
      Value = P; P += Length;
      Pos = ((MTK_U32)(P - B) + 3) & ~3U;
      if (Pos > OffStruct + StructSize) return MtkBootInvalidFdt;
      P = B + Pos; N = &Nodes[Depth - 1];
      if (Depth == 1 && Equal(Name, "compatible"))
        SupportedPlatform = StringListHas(Value, Length, "mediatek,MT6789") ||
                            StringListHas(Value, Length, "mediatek,mt6789");
      if (Equal(Name, "status")) {
        if (!String(Value, Length, "okay") && !String(Value, Length, "ok")) N->Disabled = 1;
      } else if (Equal(Name, "#address-cells") || Equal(Name, "#size-cells")) {
        if (Length != 4) return MtkBootInvalidFdt;
        if (Name[1] == 'a') N->AddressCells = Be32(Value);
        else N->SizeCells = Be32(Value);
      } else if (Equal(Name, "device_type") && Depth == 2 && String(Value, Length, "memory")) {
        N->Role = RoleMemory;
      } else if (Equal(Name, "reg")) {
        if (N->Reg) return MtkBootInvalidFdt;
        N->Reg = Value; N->RegSize = Length;
      } else if (Equal(Name, "size") && N->Role == RoleReserved && !N->Reg) {
        /* Dynamic Linux CMA is a future allocation, not an allocated firmware
           reservation. LK's concrete reg/memreserve carveouts take precedence. */
        continue;
      } else if (Equal(Name, "compatible") && StringListHas(Value, Length, "simple-framebuffer")) {
        N->SimpleFb = 1;
      } else if (Equal(Name, "width") || Equal(Name, "height") || Equal(Name, "stride")) {
        if (Length != 4) continue;
        if (Name[0] == 'w') N->Width = Be32(Value);
        else if (Name[0] == 'h') N->Height = Be32(Value);
        else N->Stride = Be32(Value);
      } else if (Equal(Name, "format")) {
        if (String(Value, Length, "a8r8g8b8") || String(Value, Length, "x8r8g8b8")) N->Format = MTK_PIXEL_BGRX;
        if (String(Value, Length, "a8b8g8r8") || String(Value, Length, "x8b8g8r8")) N->Format = MTK_PIXEL_RGBX;
      }
      if (N->Role != RoleChosen) continue;
      if (Equal(Name, "bootargs")) {
        BootArgs = Value; BootArgsSize = Length;
      } else if (Equal(Name, "linux,initrd-start") || Equal(Name, "linux,initrd-end")) {
        if (Length != 4 && Length != 8) return MtkBootInvalidRange;
        Address = Length == 8 ? Be64(Value) : Be32(Value);
        if (Equal(Name, "linux,initrd-start")) { InitrdStart = Address; HaveInitrdStart = 1; }
        else { InitrdEnd = Address; HaveInitrdEnd = 1; }
      } else if (Equal(Name, "atag,videolfb")) {
        if (Length < 21 || HaveVideoTag) return MtkBootInvalidDisplay;
        TagBuffer = ((MTK_U64)Le32(Value + 4) << 32) | Le32(Value);
        Info->PanelFound = Le32(Value + 8);
        TagSize = Le32(Value + 16);
        if (!CopyString(Info->PanelName, sizeof(Info->PanelName), Value + 20, Length - 20))
          return MtkBootInvalidDisplay;
        HaveVideoTag = 1;
      } else if (Equal(Name, "atag,videolfb-fb_base_h") && Length == 4) {
        FbHigh = Be32(Value); HaveFbHigh = 1;
      } else if (Equal(Name, "atag,videolfb-fb_base_l") && Length == 4) {
        FbLow = Be32(Value); HaveFbLow = 1;
      } else if (Equal(Name, "atag,videolfb-islcm_inited") && Length == 4) {
        Info->PanelInitialized = Be32(Value);
      } else if (!HaveVideoTag && Equal(Name, "atag,videolfb-lcmname")) {
        if (!CopyString(Info->PanelName, sizeof(Info->PanelName), Value, Length)) return MtkBootInvalidDisplay;
      } else if (!HaveVideoTag && Equal(Name, "atag,videolfb-vramSize") && Length == 4) {
        TagSize = Be32(Value);
      } else if (!HaveVideoTag && Equal(Name, "atag,videolfb-islcmfound") && Length == 4) {
        Info->PanelFound = Be32(Value);
      }
    } else if (Token == 4) {
      continue;
    } else if (Token == 9) {
      if (Depth || !SeenRoot) return MtkBootInvalidFdt;
      Ended = 1; break;
    } else {
      return MtkBootInvalidFdt;
    }
  }
  if (!Ended || !Info->MemoryCount) return MtkBootNoMemory;
  if (!SupportedPlatform) return MtkBootUnsupportedPlatform;
  if (HaveInitrdStart != HaveInitrdEnd) return MtkBootInvalidRange;
  if (HaveInitrdStart && (InitrdStart || InitrdEnd)) {
    if (InitrdEnd <= InitrdStart) return MtkBootInvalidRange;
    Status = AddRange(Info->Reserved, &Info->ReservedCount, InitrdStart, InitrdEnd - InitrdStart);
    if (Status != MtkBootSuccess) return Status;
  }
  if (!Info->DisplayReady) {
    if (!HaveVideoTag && HaveFbHigh && HaveFbLow)
      TagBuffer = ((MTK_U64)FbHigh << 32) | FbLow;
    Info->FrameBuffer = TagBuffer;
    Info->FrameBufferSize = TagSize;
  }
  for (Pos = 0; Pos < Info->MemoryCount; ++Pos) {
    MTK_U32 Other;
    for (Other = 0; Other < Pos; ++Other) {
      if (MtkRangesOverlap(Info->Memory[Pos].Base, Info->Memory[Pos].Size,
                           Info->Memory[Other].Base, Info->Memory[Other].Size))
        return MtkBootInvalidRange;
    }
  }
  if (Info->FrameBufferSize) {
    Status = AddRange(Info->Reserved, &Info->ReservedCount,
                      Info->FrameBuffer, Info->FrameBufferSize);
    if (Status != MtkBootSuccess) return Status;
  }
  Info->Magic = MTK_BOOT_INFO_MAGIC;
  Info->Version = MTK_BOOT_INFO_VERSION;
  Info->Size = sizeof(*Info);
  Info->FdtAddress = (MTK_U64)(unsigned long long)(const void *)B;
  Info->FdtSize = Total;
  MtkConfigureTrace(Info, BootArgs, BootArgsSize);
  return MtkBootSuccess;
}

MTK_BOOT_STATUS MtkValidateBootRegion(const MTK_BOOT_INFO *Info,
                                    MTK_U64 Base, MTK_U64 Size) {
  MTK_U32 I;
  int Contained = 0;
  if (!Info || Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION || Info->Size != sizeof(*Info) ||
      Info->MemoryCount > MTK_MAX_RANGES || Info->ReservedCount > MTK_MAX_RANGES ||
      !RangeValid(Base, Size)) return MtkBootInvalidRange;
  for (I = 0; I < Info->MemoryCount; ++I) {
    if (!RangeValid(Info->Memory[I].Base, Info->Memory[I].Size)) return MtkBootInvalidRange;
    if (Base >= Info->Memory[I].Base && Base + Size <= Info->Memory[I].Base + Info->Memory[I].Size)
      Contained = 1;
  }
  if (!Contained) return MtkBootNotInMemory;
  if (MtkRangesOverlap(Base, Size, Info->FdtAddress, Info->FdtSize)) return MtkBootOverlap;
  for (I = 0; I < Info->ReservedCount; ++I) {
    if (MtkRangesOverlap(Base, Size, Info->Reserved[I].Base, Info->Reserved[I].Size))
      return MtkBootOverlap;
  }
  return MtkBootSuccess;
}
