/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BootInfo.h"
#include "BootLayout.h"

static void PutChar(char C) {
  volatile MTK_U32 *Status = (volatile MTK_U32 *)0x11002014;
  volatile MTK_U8 *Tx = (volatile MTK_U8 *)0x11002000;
  MTK_U32 Tries;
  for (Tries = 0; Tries < 100000; ++Tries) {
    if (*Status & 0x20) { *Tx = (MTK_U8)C; return; }
  }
}

static void Message(const char *S) {
  MtkTraceText(S);
  while (*S) {
    if (*S == '\n') PutChar('\r');
    PutChar(*S++);
  }
}

static void Halt(const char *Reason, MTK_BOOT_STATUS Status) {
  Message("P13001L shim: "); Message(Reason);
  { char Digit = (char)('0' + Status); Message(" "); MtkTraceAppend(&Digit, 1); PutChar(Digit); Message("\n"); }
  for (;;) __asm__ volatile("wfe");
}

static void TraceValue(const char *Label, MTK_U64 Value) {
  char Hex[19];
  MTK_U32 I;
  if (!MtkTraceReady()) return;
  Hex[0] = '0'; Hex[1] = 'x'; Hex[18] = '\n';
  for (I = 0; I < 16; ++I) Hex[2 + I] = "0123456789abcdef"[(Value >> (60 - I * 4)) & 15];
  MtkTraceText(Label); MtkTraceText("="); MtkTraceAppend(Hex, sizeof(Hex));
}

static MTK_U32 ReadDisplay32(MTK_U64 Address, void *Context) {
  MTK_U32 Value;
  (void)Context;
  TraceValue("P13001L OVL read", Address);
  Value = *(volatile MTK_U32 *)(uintptr_t)Address;
  TraceValue("P13001L OVL value", Value);
  return Value;
}

void BootShimMain(const void *Fdt, const MTK_U8 *Payload, MTK_U64 PayloadSize,
                  MTK_U64 SourceBase, MTK_U64 SourceSize, MTK_U64 EntryDaif) {
  MTK_BOOT_INFO Info;
  MTK_BOOT_STATUS Status;
  MTK_U64 FdtAddress = (MTK_U64)(uintptr_t)Fdt;
  MTK_U32 FdtSize;
  const MTK_U8 *B = Fdt;
  MTK_U8 *Dest;
  MTK_U64 I;
  MTK_U64 MemoryTotal = 0, CacheType, CacheLine;
  /* Only dereference the explicit handoff. Do not scan RAM for a DTB. */
  if ((FdtAddress & 7) || FdtAddress < 0x40000000ULL ||
      FdtAddress > 0x240000000ULL - 40)
    Halt("invalid FDT pointer", MtkBootInvalidFdt);
  FdtSize = ((MTK_U32)B[4] << 24) | ((MTK_U32)B[5] << 16) |
            ((MTK_U32)B[6] << 8) | B[7];
  if (FdtSize < 40 || FdtSize > MTK_MAX_FDT_SIZE ||
      FdtAddress > 0x240000000ULL - FdtSize)
    Halt("invalid FDT size", MtkBootInvalidFdt);
  Status = MtkParseBootFdt(Fdt, FdtSize, &Info);
  if (Status != MtkBootSuccess) Halt("FDT decode failed", Status);
  if (Info.FrameBufferSize &&
      MtkRangesOverlap(Info.FrameBuffer, Info.FrameBufferSize, SourceBase, SourceSize))
    Halt("framebuffer overlaps input", MtkBootOverlap);
  MTK_BOOT_STAGE(&Info, 1);
  { int Attached = MtkTraceAttach(&Info, 1);
    MTK_BOOT_STAGE(&Info, 2);
    if (Attached) Message("P13001L trace-r3: persistent PMSG trace enabled\n");
  }
  Message("P13001L shim: FDT parsed\n");
  MTK_BOOT_STAGE(&Info, 3);
  TraceValue("P13001L shim source", SourceBase);
  TraceValue("P13001L LK entry DAIF", EntryDaif);
  { MTK_U64 Mask; __asm__ volatile("mrs %0, daif" : "=r"(Mask)); TraceValue("P13001L shim DAIF", Mask); }
  { MTK_U64 El; __asm__ volatile("mrs %0, CurrentEL" : "=r"(El)); TraceValue("P13001L CurrentEL", El); }
  TraceValue("P13001L handoff FDT", FdtAddress);
  for (I = 0; I < Info.MemoryCount; ++I) {
    if (Info.Memory[I].Base < 0x40000000ULL ||
        Info.Memory[I].Base + Info.Memory[I].Size > 0x240000000ULL)
      Halt("RAM outside the 8GB platform", MtkBootInvalidRange);
    MemoryTotal += Info.Memory[I].Size;
  }
  /* A shipped base DTB still contains a 1GB placeholder. It is not the final
     handoff for this 8GB board; never silently boot against that template. */
  if (MemoryTotal < 0x1c0000000ULL || MemoryTotal > 0x200000000ULL)
    Halt("RAM handoff is incomplete", MtkBootInvalidRange);
  Status = MtkValidateBootRegion(&Info, P13001L_FD_BASE, P13001L_WINDOW_SIZE);
  if (Status != MtkBootSuccess) Halt("bootstrap window unavailable", Status);
  Message("P13001L shim: bootstrap window available\n");
  if (Info.FrameBufferSize && (Info.FrameBuffer < 0x40000000ULL ||
      Info.FrameBuffer + Info.FrameBufferSize > 0x240000000ULL))
    Halt("invalid framebuffer range", MtkBootInvalidDisplay);
  Message("P13001L shim: reading active scanout\n");
  MTK_BOOT_STAGE(&Info, 4);
  Status = MtkInheritScanout(&Info, ReadDisplay32, 0);
  MTK_BOOT_STAGE(&Info, 5);
#ifdef MTK_ENABLE_VISUAL_STAGES
  if (Info.PanelFound && Info.FrameBufferSize && Status != MtkBootSuccess)
    Halt("diagnostic: unsupported scanout", Status);
#endif
  TraceValue("P13001L framebuffer", Info.FrameBuffer);
  TraceValue("P13001L width", Info.Width);
  TraceValue("P13001L height", Info.Height);
  TraceValue("P13001L stride", Info.Stride);
  Message(Status == MtkBootSuccess ? "P13001L shim: inherited LK scanout\n" :
                                   "P13001L shim: serial display fallback\n");
  if (PayloadSize != P13001L_FD_SIZE ||
      MtkRangesOverlap(SourceBase, SourceSize, P13001L_FD_BASE, P13001L_WINDOW_SIZE))
    Halt("input overlaps bootstrap window", MtkBootOverlap);
  Dest = (MTK_U8 *)(uintptr_t)P13001L_FD_BASE;
  for (I = 0; I < PayloadSize; ++I) Dest[I] = Payload[I];
  Dest = (MTK_U8 *)(uintptr_t)P13001L_INFO_BASE;
  for (I = 0; I < sizeof(Info); ++I) Dest[I] = ((const MTK_U8 *)&Info)[I];
  /* Publish copied instructions before transferring control. The Android ARM64
     entry ABI requires the MMU off; SEC establishes its own MMU afterwards. */
  __asm__ volatile("mrs %0, ctr_el0" : "=r"(CacheType));
  CacheLine = 4ULL << ((CacheType >> 16) & 15);
  for (I = P13001L_FD_BASE; I < P13001L_INFO_BASE + sizeof(Info); I += CacheLine)
    __asm__ volatile("dc cvau, %0" :: "r"(I) : "memory");
  __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" ::: "memory");
  Message("P13001L shim: validated LK handoff\n");
  MTK_BOOT_STAGE(&Info, 6);
  ((void (*)(const MTK_BOOT_INFO *))(uintptr_t)P13001L_FD_BASE)(
    (const MTK_BOOT_INFO *)(uintptr_t)P13001L_INFO_BASE);
  Halt("SEC returned", MtkBootInvalidFdt);
}
