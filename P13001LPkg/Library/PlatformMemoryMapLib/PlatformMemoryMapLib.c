/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/PlatformMemoryMapLib.h>
#include "BootInfo.h"
#include "BootLayout.h"

STATIC ARM_MEMORY_REGION_DESCRIPTOR_EX mMap[MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT];
STATIC UINTN mCount;
STATIC BOOLEAN mReady;

STATIC VOID Fail(VOID) {
  DEBUG((DEBUG_ERROR, "P13001L: invalid or excessive memory handoff\n"));
  CpuDeadLoop();
}

STATIC VOID Add(CONST CHAR8 *Name, UINT64 Base, UINT64 Size, BOOLEAN Reserved,
                EFI_MEMORY_TYPE Type, ARM_MEMORY_REGION_ATTRIBUTES Attributes) {
  ARM_MEMORY_REGION_DESCRIPTOR_EX *D;
  if (Size == 0) return;
  if (mCount + 1 >= ARRAY_SIZE(mMap)) Fail();
  D = &mMap[mCount++];
  AsciiStrCpyS(D->Name, sizeof(D->Name), Name);
  D->Address = Base; D->Length = Size; D->HobOption = AddMem;
  D->ResourceType = Reserved ? MEM_RES : SYS_MEM;
  D->ResourceAttribute = SYS_MEM_CAP;
  D->MemoryType = Type; D->ArmAttributes = Attributes;
}

STATIC UINT64 PageDown(UINT64 N) { return N & ~(UINT64)0xfff; }
STATIC UINT64 PageUp(UINT64 N) {
  if (N > MAX_UINT64 - 0xfff) Fail();
  return (N + 0xfff) & ~(UINT64)0xfff;
}

STATIC BOOLEAN Inside(UINT64 Base, UINT64 End, UINT64 Rbase, UINT64 Rsize) {
  return Rsize && Base >= Rbase && End <= Rbase + Rsize;
}

STATIC VOID Boundary(UINT64 *Points, UINTN *Count, UINT64 Value, UINT64 Low, UINT64 High) {
  UINTN I, J;
  if (Value <= Low || Value >= High) return;
  for (I = 0; I < *Count; ++I) {
    if (Points[I] == Value) return;
    if (Points[I] > Value) break;
  }
  if (*Count >= 2 * MTK_MAX_RANGES + 24) Fail();
  for (J = *Count; J > I; --J) Points[J] = Points[J - 1];
  Points[I] = Value; ++*Count;
}

STATIC BOOLEAN Covered(CONST MTK_BOOT_INFO *Info, UINT64 Base, UINT64 Size) {
  UINTN I;
  for (I = 0; I < Info->MemoryCount; ++I)
    if (Inside(Base, Base + Size, Info->Memory[I].Base, Info->Memory[I].Size)) return TRUE;
  return FALSE;
}

ARM_MEMORY_REGION_DESCRIPTOR_EX *GetPlatformMemoryMap(VOID) {
  CONST MTK_BOOT_INFO *Info = (CONST VOID *)(UINTN)P13001L_INFO_BASE;
  UINTN Bank, I, J, Count;
  UINT64 Points[2 * MTK_MAX_RANGES + 24], Low, High, Base, End;
  UINT64 FdtBase, FdtSize;
  BOOLEAN Reserved, Fb;
  CONST CHAR8 *Name;
  EFI_MEMORY_TYPE Type;
  if (mReady) return mMap;
  if (MtkValidateBootRegion(Info, P13001L_FD_BASE, P13001L_WINDOW_SIZE) != MtkBootSuccess) Fail();
  FdtBase = PageDown(Info->FdtAddress);
  FdtSize = PageUp(Info->FdtAddress + Info->FdtSize) - FdtBase;
  Add("Peripherals", 0, 0x1b000000, TRUE, EfiMemoryMappedIO, NS_DEVICE);
  for (Bank = 0; Bank < Info->MemoryCount; ++Bank) {
    Low = PageUp(Info->Memory[Bank].Base);
    High = PageDown(Info->Memory[Bank].Base + Info->Memory[Bank].Size);
    if (Low >= High) continue;
    Points[0] = Low; Points[1] = High; Count = 2;
    for (I = 0; I < Info->ReservedCount; ++I) {
      Boundary(Points, &Count, PageDown(Info->Reserved[I].Base), Low, High);
      Boundary(Points, &Count, PageUp(Info->Reserved[I].Base + Info->Reserved[I].Size), Low, High);
    }
    Boundary(Points, &Count, FdtBase, Low, High);
    Boundary(Points, &Count, FdtBase + FdtSize, Low, High);
    Boundary(Points, &Count, P13001L_FD_BASE, Low, High);
    Boundary(Points, &Count, P13001L_INFO_BASE, Low, High);
    Boundary(Points, &Count, P13001L_STACK_BASE, Low, High);
    Boundary(Points, &Count, P13001L_VECTOR_BASE, Low, High);
    Boundary(Points, &Count, P13001L_VECTOR_BASE + P13001L_VECTOR_SIZE, Low, High);
    Boundary(Points, &Count, P13001L_POOL_BASE, Low, High);
    Boundary(Points, &Count, P13001L_POOL_BASE + P13001L_POOL_SIZE, Low, High);
    for (I = 0; I + 1 < Count; ++I) {
      Base = Points[I]; End = Points[I + 1];
      Reserved = FALSE; Type = EfiConventionalMemory; Name = "LK RAM";
      for (J = 0; J < Info->ReservedCount; ++J) {
        if (MtkRangesOverlap(Base, End - Base, Info->Reserved[J].Base, Info->Reserved[J].Size)) {
          Reserved = TRUE; Type = EfiReservedMemoryType; Name = "LK reserved";
        }
      }
      if (Inside(Base, End, FdtBase, FdtSize)) {
        Reserved = TRUE; Type = EfiReservedMemoryType; Name = "LK FDT";
      }
      if (Inside(Base, End, P13001L_FD_BASE, P13001L_FD_SIZE)) { Type = EfiBootServicesCode; Name = "UEFI FD"; }
      if (Inside(Base, End, P13001L_INFO_BASE, P13001L_INFO_SIZE)) { Type = EfiBootServicesData; Name = "LK handoff"; }
      if (Inside(Base, End, P13001L_STACK_BASE, P13001L_STACK_SIZE)) { Type = EfiBootServicesData; Name = "UEFI Stack"; }
      if (Inside(Base, End, P13001L_VECTOR_BASE, P13001L_VECTOR_SIZE)) { Type = EfiBootServicesCode; Name = "CPU Vectors"; }
      if (Inside(Base, End, P13001L_VECTOR_BASE + P13001L_VECTOR_SIZE,
                 P13001L_POOL_BASE - P13001L_VECTOR_BASE - P13001L_VECTOR_SIZE)) {
        Type = EfiBootServicesData; Name = "Bootstrap padding";
      }
      Fb = Info->FrameBufferSize && MtkRangesOverlap(Base, End - Base, Info->FrameBuffer, Info->FrameBufferSize);
      if (Fb) Name = "Framebuffer";
      Add(Name, Base, End - Base, Reserved, Type, Fb ? WRITE_THROUGH : WRITE_BACK);
    }
  }
  if (!Covered(Info, FdtBase, FdtSize)) Add("LK FDT", FdtBase, FdtSize, TRUE, Reserv, WRITE_BACK);
  if (Info->FrameBufferSize && !Covered(Info, Info->FrameBuffer, Info->FrameBufferSize))
    Add("Framebuffer", PageDown(Info->FrameBuffer),
        PageUp(Info->FrameBuffer + Info->FrameBufferSize) - PageDown(Info->FrameBuffer), TRUE, Reserv, WRITE_THROUGH);
  ZeroMem(&mMap[mCount], sizeof(mMap[mCount]));
  mReady = TRUE;
  return mMap;
}
