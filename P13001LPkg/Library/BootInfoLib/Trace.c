/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Diagnostic writer for Linux 5.10's non-ECC persistent_ram PMSG format.
 * Addresses come from LK's bootargs and must belong to its reserved memory.
 * An existing DBGC header is required; unknown layouts are left untouched.
 */
#include "BootInfo.h"

#define TRACE_SIGNATURE 0x43474244U
#define TRACE_HEADER 12U
#define U64_MAX_VALUE (~(MTK_U64)0)
static volatile MTK_U32 *mHeader;
static MTK_U32 mCapacity;

static int Within(MTK_U64 Base, MTK_U64 Size, MTK_U64 Outer, MTK_U64 Length) {
  return Size && Length && Base <= U64_MAX_VALUE - Size &&
    Outer <= U64_MAX_VALUE - Length && Base >= Outer && Base + Size <= Outer + Length;
}

static int Reserved(const MTK_BOOT_INFO *Info, MTK_U64 Base, MTK_U64 Size) {
  MTK_U32 I;
  if (Info->ReservedCount > MTK_MAX_RANGES) return 0;
  for (I = 0; I < Info->ReservedCount; ++I)
    if (Within(Base, Size, Info->Reserved[I].Base, Info->Reserved[I].Size)) return 1;
  return 0;
}

static int Ram(const MTK_BOOT_INFO *Info, MTK_U64 Base, MTK_U64 Size) {
  MTK_U32 I;
  if (Info->MemoryCount > MTK_MAX_RANGES) return 0;
  for (I = 0; I < Info->MemoryCount; ++I)
    if (Within(Base, Size, Info->Memory[I].Base, Info->Memory[I].Size)) return 1;
  return 0;
}

static int Key(const MTK_U8 *Data, MTK_U32 Size, const char *Name, MTK_U32 *Used) {
  MTK_U32 I = 0;
  while (I < Size && Name[I] && Data[I] == (MTK_U8)Name[I]) ++I;
  if (Name[I] || I == Size || Data[I] != '=') return 0;
  *Used = I + 1;
  return 1;
}

static int Number(const MTK_U8 *Data, MTK_U32 Size, MTK_U64 *Out) {
  MTK_U32 I = 0, Base = 10, Digit;
  MTK_U64 Value = 0;
  if (Size > 2 && Data[0] == '0' && (Data[1] == 'x' || Data[1] == 'X')) { Base = 16; I = 2; }
  if (I == Size) return 0;
  for (; I < Size; ++I) {
    if (Data[I] >= '0' && Data[I] <= '9') Digit = Data[I] - '0';
    else if (Data[I] >= 'a' && Data[I] <= 'f') Digit = Data[I] - 'a' + 10;
    else if (Data[I] >= 'A' && Data[I] <= 'F') Digit = Data[I] - 'A' + 10;
    else return 0;
    if (Digit >= Base || Value > (U64_MAX_VALUE - Digit) / Base) return 0;
    Value = Value * Base + Digit;
  }
  *Out = Value;
  return 1;
}

void MtkConfigureTrace(MTK_BOOT_INFO *Info, const MTK_U8 *Args, MTK_U32 Length) {
  MTK_U64 Values[4] = {0, 0, 0, 0}, Address, Size;
  /* Inline bytes keep the raw pre-relocation shim free of absolute string pointers. */
  const char Names[4][24] = {"ramoops.mem_address", "ramoops.mem_size", "ramoops.pmsg_size", "ramoops.ecc"};
  MTK_U32 Pos = 0, Start, N, Used, I, Seen = 0;
  if (!Info) return;
  Info->TraceBuffer = Info->TraceBufferSize = 0;
  if (!Args || !Length || Length > 65536 || Args[Length - 1] != 0) return;
  while (Pos < Length && Args[Pos]) {
    while (Pos < Length && (Args[Pos] == ' ' || Args[Pos] == '\t' || Args[Pos] == '\n')) ++Pos;
    Start = Pos;
    while (Pos < Length && Args[Pos] && Args[Pos] != ' ' && Args[Pos] != '\t' && Args[Pos] != '\n') ++Pos;
    N = Pos - Start;
    if (!N) break;
    for (I = 0; I < 4; ++I) {
      if (!Key(Args + Start, N, Names[I], &Used)) continue;
      if ((Seen & (1U << I)) || !Number(Args + Start + Used, N - Used, &Values[I])) return;
      Seen |= 1U << I;
    }
  }
  /* The PMSG zone is last in the supported ramoops layout. Its existing header
     is checked on attach, so rounding differences cannot authorize a write. */
  Size = Values[2];
  if ((Seen & 7) != 7 || Values[3] || Size < 4096 || Size > 0x100000 || (Size & (Size - 1)) ||
      Values[1] < Size || Values[1] > 0x4000000 || Values[0] > U64_MAX_VALUE - Values[1] ||
      !Reserved(Info, Values[0], Values[1]) || !Ram(Info, Values[0], Values[1])) return;
  Address = Values[0] + Values[1] - Size;
  if ((Address & 3) || MtkRangesOverlap(Address, Size, Info->FdtAddress, Info->FdtSize)) return;
  Info->TraceBuffer = Address;
  Info->TraceBufferSize = Size;
}

static MTK_U64 MaskInterrupts(void) {
  MTK_U64 Old = 0;
#if defined(__aarch64__)
  __asm__ volatile("mrs %0, daif\n\tmsr daifset, #0xf" : "=r"(Old) :: "memory");
#endif
  return Old;
}

static void RestoreInterrupts(MTK_U64 Old) {
#if defined(__aarch64__)
  __asm__ volatile("msr daif, %0" :: "r"(Old) : "memory");
#else
  (void)Old;
#endif
}

static void Commit(const volatile void *Pointer, MTK_U64 Size) {
#if defined(__aarch64__)
  MTK_U64 Ctr, Line, P = (MTK_U64)(MTK_UINTPTR)Pointer, End = P + Size;
  __asm__ volatile("mrs %0, ctr_el0" : "=r"(Ctr));
  Line = 4ULL << ((Ctr >> 16) & 15);
  for (P &= ~(Line - 1); P < End; P += Line)
    __asm__ volatile("dc cvac, %0" :: "r"(P) : "memory");
  __asm__ volatile("dsb sy" ::: "memory");
#else
  (void)Pointer; (void)Size;
#endif
}

int MtkTraceAttach(const MTK_BOOT_INFO *Info, int Reset) {
  volatile MTK_U32 *Header;
  MTK_U32 Capacity;
  mHeader = 0; mCapacity = 0;
  if (!Info || Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info) || (Info->TraceBuffer & 3) ||
      Info->TraceBufferSize < 4096 || Info->TraceBufferSize > 0x100000 ||
      !Reserved(Info, Info->TraceBuffer, Info->TraceBufferSize) ||
      !Ram(Info, Info->TraceBuffer, Info->TraceBufferSize) ||
      MtkRangesOverlap(Info->TraceBuffer, Info->TraceBufferSize, Info->FdtAddress, Info->FdtSize)) return 0;
  Header = (volatile MTK_U32 *)(MTK_UINTPTR)Info->TraceBuffer;
  Capacity = (MTK_U32)Info->TraceBufferSize - TRACE_HEADER;
  if (Header[0] != TRACE_SIGNATURE || Header[1] >= Capacity || Header[2] > Capacity ||
      (Header[2] < Capacity && Header[1] != Header[2])) return 0;
  if (Reset) { Header[1] = 0; Header[2] = 0; Commit(Header, TRACE_HEADER); }
  mHeader = Header; mCapacity = Capacity;
  return 1;
}

int MtkTraceReady(void) { return mHeader != 0; }

void MtkTraceAppend(const void *Data, MTK_U64 Size) {
  const MTK_U8 *Bytes = Data;
  volatile MTK_U8 *Dest;
  MTK_U32 Start, Used, First, I, Count;
  MTK_U64 Old;
  if (!mHeader || !Data || !Size) return;
  Old = MaskInterrupts();
  Start = mHeader[1]; Used = mHeader[2];
  if (mHeader[0] != TRACE_SIGNATURE || Start >= mCapacity || Used > mCapacity) {
    mHeader = 0; RestoreInterrupts(Old); return;
  }
  if (Size > mCapacity) { Bytes += Size - mCapacity; Size = mCapacity; }
  Count = (MTK_U32)Size;
  First = Count < mCapacity - Start ? Count : mCapacity - Start;
  Dest = (volatile MTK_U8 *)mHeader + TRACE_HEADER;
  for (I = 0; I < First; ++I) Dest[Start + I] = Bytes[I];
  for (I = First; I < Count; ++I) Dest[I - First] = Bytes[I];
  Commit(Dest + Start, First);
  if (Count > First) Commit(Dest, Count - First);
  mHeader[1] = (Start + Count) % mCapacity;
  mHeader[2] = Count > mCapacity - Used ? mCapacity : Used + Count;
  Commit(mHeader, TRACE_HEADER);
  RestoreInterrupts(Old);
}

void MtkTraceText(const char *Text) {
  MTK_U32 N = 0;
  if (!Text) return;
  while (Text[N]) ++N;
  MtkTraceAppend(Text, N);
}

static void Hex(MTK_U64 Value) {
  char Out[18];
  MTK_U32 I;
  Out[0] = '0'; Out[1] = 'x';
  for (I = 0; I < 16; ++I) Out[2 + I] = "0123456789abcdef"[(Value >> (60 - 4 * I)) & 15];
  MtkTraceAppend(Out, sizeof(Out));
}

void MtkTraceException(MTK_U64 Esr, MTK_U64 Elr, MTK_U64 Far, MTK_U64 El) {
  MtkTraceText("\nP13001L exception: CurrentEL="); Hex(El);
  MtkTraceText(" ESR="); Hex(Esr);
  MtkTraceText(" ELR="); Hex(Elr);
  MtkTraceText(" FAR="); Hex(Far);
  MtkTraceText("\n");
}
