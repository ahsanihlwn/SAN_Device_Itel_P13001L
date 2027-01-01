/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * P13001L pogo input, reconstructed from the supplied dock daemon/module,
 * pinctrl and clock-gate tables. UART2 RX only; UART0 debug is independent.
 */
#include <PiDxe.h>
#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Guid/ShellVariableGuid.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/AcpiTable.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextInEx.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "DockKeys.h"
#include "DockDisplay.h"
#include "PogoDiag.h"

extern EFI_GUID gP13001LBootInfoHobGuid;
#define QUEUE_SIZE 32
#define NOTIFY_SIZE 64
STATIC DOCK_KEYS mKeys;
STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL mInput;
STATIC EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL mInputEx;
STATIC EFI_KEY_DATA mQueue[QUEUE_SIZE], mNotifyQueue[QUEUE_SIZE];
STATIC UINTN mRead, mWrite, mNRead, mNWrite;
STATIC EFI_EVENT mPoll, mNotifyEvent, mExitEvent, mReadyEvent;
STATIC BOOLEAN mExited, mPowered;
STATIC CONST MTK_BOOT_INFO *mDisplay;
STATIC UINT32 mTicks, mRxBytes, mRxErrors, mPackets, mKeyEvents, mKeyReads, mLastLsr;
STATIC UINT32 mPollCalls;
STATIC UINT32 mDockChanges, mPowerChanges;
STATIC UINT32 mBaudDivisor, mEfrReadback;
STATIC UINT64 mStartMs, mFirstRxMs, mLastRxMs;
STATIC UINTN mRxIesAddress;
STATIC UINT32 mTxPin, mRxIesBit;
STATIC BOOLEAN mLastPresent;
STATIC EFI_GUID mDiagGuid = P13001L_POGO_DIAG_GUID;
STATIC INT32 mFooterResult;
STATIC BOOLEAN mPainted;
STATIC UINT64 mLastDrawMs;
STATIC BOOLEAN mAcpiInstalled;
/* Compiled from SAN_Device_Itel_P13001L/Acpi/PogoDock.asl via ACPICA iasl (0E/0W):
 * \_SB.POGO, _HID("SANI000F"), _CRS = Memory32Fixed(0x11004000, 0x1000) */
STATIC CONST UINT8 mPogoDockAml[102] = {
  0x53,0x53,0x44,0x54,0x66,0x00,0x00,0x00,
  0x02,0x91,0x53,0x41,0x4E,0x20,0x49,0x20,
  0x4D,0x74,0x6B,0x50,0x4F,0x47,0x4F,0x20,
  0x01,0x00,0x00,0x00,0x49,0x4E,0x54,0x4C,
  0x12,0x12,0x25,0x20,0x10,0x41,0x04,0x5C,
  0x5F,0x53,0x42,0x5F,0x5B,0x82,0x38,0x50,
  0x4F,0x47,0x4F,0x08,0x5F,0x48,0x49,0x44,
  0x0D,0x53,0x41,0x4E,0x49,0x30,0x30,0x30,
  0x46,0x00,0x08,0x5F,0x55,0x49,0x44,0x00,
  0x08,0x5F,0x53,0x54,0x41,0x0A,0x0F,0x08,
  0x5F,0x43,0x52,0x53,0x11,0x11,0x0A,0x0E,
  0x86,0x09,0x00,0x01,0x00,0x40,0x00,0x11,
  0x00,0x10,0x00,0x00,0x79,0x00
};
#ifdef MTK_POGO_DIAGNOSTICS
STATIC CONST BOOLEAN mShowDiagnostics = TRUE;
#else
STATIC CONST BOOLEAN mShowDiagnostics = FALSE;
#endif
STATIC UINT8 mRaw[16];
STATIC UINTN mUart, mGpio, mInfra;
STATIC UINT32 mPowerPin, mDetectPin, mPowerLow, mDetectLow, mRxPin, mRxModes[3], mTxModes[3];
STATIC struct {
  BOOLEAN Active;
  EFI_KEY_DATA Key;
  EFI_KEY_NOTIFY_FUNCTION Function;
} mNotifies[NOTIFY_SIZE];
STATIC struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath = {
  {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, {sizeof(VENDOR_DEVICE_PATH), 0}},
   {0xb3089ec8,0x8874,0x437a,{0xa6,0xe3,0xdf,0xb1,0x30,0x01,0x00,0x10}}},
  {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {sizeof(EFI_DEVICE_PATH_PROTOCOL),0}}
};

STATIC UINT64 NowMs(VOID) { return GetTimeInNanoSecond(GetPerformanceCounter()) / 1000000; }

STATIC VOID SetStatus(CONST CHAR16 *Text) {
  gRT->SetVariable(L"P13001L_POGO", &gShellVariableGuid,
                   EFI_VARIABLE_BOOTSERVICE_ACCESS, StrSize(Text), (VOID *)Text);
}

STATIC CONST fdt32_t *Cells(CONST VOID *Fdt, INT32 Node, CONST CHAR8 *Name, INT32 Bytes) {
  INT32 Size;
  CONST fdt32_t *P = fdt_getprop(Fdt, Node, Name, &Size);
  return P != NULL && Size == Bytes ? P : NULL;
}

STATIC UINT64 RegBase(CONST VOID *Fdt, INT32 Node) {
  INT32 Size;
  CONST fdt32_t *P = fdt_getprop(Fdt, Node, "reg", &Size);
  if (P == NULL || Size < 16) return 0;
  return LShiftU64(fdt32_to_cpu(P[0]),32) | fdt32_to_cpu(P[1]);
}

STATIC EFI_STATUS ReadConfiguration(VOID) {
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  VOID *Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  CONST fdt32_t *Power, *Detect, *Clock, *Frequency;
  CONST CHAR8 *Alias;
  INT32 Dock, Gpio, Uart, Aliases, Baud, Infra, Size;
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  Fdt = (VOID *)(UINTN)Info->FdtAddress;
  if (fdt_check_header(Fdt) || (UINT32)fdt_totalsize(Fdt) != Info->FdtSize) return EFI_COMPROMISED_DATA;
  Dock = fdt_node_offset_by_compatible(Fdt,-1,"mediatek, mid_docking");
  if (Dock < 0) return EFI_NOT_FOUND;
  Alias = fdt_getprop(Fdt,Dock,"status",&Size);
  if (Alias != NULL && (Size < 3 || Alias[Size-1] != 0 ||
      (AsciiStrCmp(Alias,"okay") != 0 && AsciiStrCmp(Alias,"ok") != 0))) return EFI_UNSUPPORTED;
  Power = Cells(Fdt,Dock,"dock_bus-gpios",12);
  Detect = Cells(Fdt,Dock,"dock_in-gpios",12);
  if (Power == NULL || Detect == NULL || Power[0] != Detect[0]) return EFI_UNSUPPORTED;
  Gpio = fdt_node_offset_by_phandle(Fdt,fdt32_to_cpu(Power[0]));
  if (Gpio < 0 || fdt_node_check_compatible(Fdt,Gpio,"mediatek,mt6789-pinctrl")) return EFI_UNSUPPORTED;
  mGpio = (UINTN)RegBase(Fdt,Gpio);
  mPowerPin = fdt32_to_cpu(Power[1]); mDetectPin = fdt32_to_cpu(Detect[1]);
  mPowerLow = fdt32_to_cpu(Power[2]); mDetectLow = fdt32_to_cpu(Detect[2]);
  if (mGpio != 0x10005000 || mPowerPin >= 188 || mDetectPin >= 188 ||
      mPowerPin == mDetectPin || mPowerLow > 1 || mDetectLow > 1) return EFI_UNSUPPORTED;
  Aliases = fdt_path_offset(Fdt,"/aliases");
  Alias = Aliases < 0 ? NULL : fdt_getprop(Fdt,Aliases,"serial2",&Size);
  if (Alias == NULL && Aliases >= 0) Alias = fdt_getprop(Fdt,Aliases,"uart2",&Size);
  if (Alias != NULL) {
    if (Size < 2 || Alias[Size-1] != 0) return EFI_COMPROMISED_DATA;
    Uart = fdt_path_offset(Fdt,Alias);
  } else {
    /* The supplied vendor tree names UART2 only in __symbols__, not aliases.
       Resolve its actual compatible/reg node, without depending on debug labels. */
    Uart = -1;
    while ((Uart = fdt_node_offset_by_compatible(Fdt,Uart,"mediatek,mt6577-uart")) >= 0)
      if (RegBase(Fdt,Uart) == 0x11004000) break;
  }
  if (Uart < 0 || fdt_node_check_compatible(Fdt,Uart,"mediatek,mt6577-uart")) return EFI_UNSUPPORTED;
  Alias = fdt_getprop(Fdt,Uart,"status",&Size);
  if (Alias != NULL && (Size < 3 || Alias[Size-1] != 0 ||
      (AsciiStrCmp(Alias,"okay") != 0 && AsciiStrCmp(Alias,"ok") != 0))) return EFI_UNSUPPORTED;
  mUart = (UINTN)RegBase(Fdt,Uart);
  Clock = Cells(Fdt,Uart,"clocks",12);
  if (mUart != 0x11004000 || Clock == NULL || fdt32_to_cpu(Clock[2]) != 15) return EFI_UNSUPPORTED;
  Baud = fdt_node_offset_by_phandle(Fdt,fdt32_to_cpu(Clock[0]));
  Infra = fdt_node_offset_by_phandle(Fdt,fdt32_to_cpu(Clock[1]));
  if (Baud < 0 || Infra < 0 || fdt_node_check_compatible(Fdt,Infra,"mediatek,mt6789-infracfg_ao")) return EFI_UNSUPPORTED;
  Frequency = Cells(Fdt,Baud,"clock-frequency",4);
  mInfra = (UINTN)RegBase(Fdt,Infra);
  if (Frequency == NULL || fdt32_to_cpu(Frequency[0]) != 26000000 || mInfra != 0x10001000) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}

STATIC UINT32 PinMode(UINT32 Pin) {
  return (MmioRead32(mGpio + 0x300 + (Pin / 8) * 0x10) >> ((Pin % 8) * 4)) & 15;
}

STATIC VOID GpioMode(UINT32 Pin) {
  UINTN Reg = mGpio + 0x300 + (Pin / 8) * 0x10;
  MmioAnd32(Reg, ~(15U << ((Pin % 8) * 4)));
}

STATIC BOOLEAN Present(VOID) {
  UINT32 Raw = (MmioRead32(mGpio + 0x200 + (mDetectPin / 32) * 0x10) >> (mDetectPin % 32)) & 1;
  /* The stock dock driver treats the logical low level as attached. */
  return (Raw ^ mDetectLow) == 0;
}

STATIC VOID Power(BOOLEAN On) {
  BOOLEAN High = On != (mPowerLow != 0);
  MmioWrite32(mGpio + 0x100 + (mPowerPin / 32) * 0x10 + (High ? 4 : 8), 1U << (mPowerPin % 32));
  if (mPowered != On) ++mPowerChanges;
  mPowered = On;
}

STATIC EFI_STATUS HardwareInit(VOID) {
  STATIC CONST UINT32 Pins[3][3] = {{28,29,5},{88,89,4},{183,182,5}};
  /* Per-pin input-enable fields from the supplied pinctrl-mt6789.ko. */
  STATIC CONST UINTN IesAddress[3] = {0x11e200e0,0x11e200c0,0x11ea0070};
  STATIC CONST UINT32 IesBit[3] = {25,28,16};
  UINTN I;
  BOOLEAN Match = FALSE;
  for (I = 0; I < 3; ++I) {
    mRxModes[I] = PinMode(Pins[I][1]);
    mTxModes[I] = PinMode(Pins[I][0]);
    /* This driver receives only; leave TX ownership/mux untouched. */
    if (mRxModes[I] == Pins[I][2]) {
      mRxPin = Pins[I][1]; Match = TRUE;
      mTxPin = Pins[I][0]; mRxIesAddress = IesAddress[I]; mRxIesBit = IesBit[I];
    }
  }
  if (!Match) return EFI_UNSUPPORTED; /* Do not guess an unconfigured RX pad. */
  MmioWrite32(mInfra + 0x84, BIT24); /* ifrao_uart2: clear gate, compiled shift 24. */
  for (I = 0; I < 1000 && (MmioRead32(mInfra + 0x90) & BIT24); ++I) MicroSecondDelay(1);
  if (MmioRead32(mInfra + 0x90) & BIT24) return EFI_DEVICE_ERROR;
  GpioMode(mDetectPin);
  MmioWrite32(mGpio + (mDetectPin / 32) * 0x10 + 8, 1U << (mDetectPin % 32));
  GpioMode(mPowerPin);
  mStartMs = NowMs();
  /* Stock probe requests dock_bus as OUT_LOW before the attach worker enables
     it. Give the peripheral a defined off interval across warm boots too. */
  Power(FALSE);
  MmioWrite32(mGpio + (mPowerPin / 32) * 0x10 + 4, 1U << (mPowerPin % 32));
  MicroSecondDelay(200000);
  /* 26 MHz / 115200, high-speed mode 3: divisor 1, 225 samples plus
     fractional compensation. All UART accesses use the documented 4-byte shift. */
  /* The supplied 8250_mtk.ko uses FEATURE_SEL (index 0x27) for the
     dedicated DLL/DLH/EFR aliases. LCR=0xbf alone does not select this bank.
     Establish ECB before clearing IER, including an inherited sleep bit. */
  MmioWrite32(mUart + 0x9c, 1);
  MmioWrite32(mUart + 0x98, 0x10); /* ECB on, software/hardware flow control off. */
  MmioWrite32(mUart + 0x9c, 0);
  MmioWrite32(mUart + 0x0c, 3);
  MmioWrite32(mUart + 0x04, 0);
  MmioWrite32(mUart + 0x10, 0);
  MmioWrite32(mUart + 0x4c, 0); /* RX is polled, no APDMA. */
  MmioWrite32(mUart + 0x44, 0);
  MmioWrite32(mUart + 0x24, 3);
  MmioWrite32(mUart + 0x34, 0);
  MmioWrite32(mUart + 0x9c, 1);
  MmioWrite32(mUart + 0x90, 1); MmioWrite32(mUart + 0x94, 0);
  mBaudDivisor = (MmioRead32(mUart + 0x90) & 0xff) |
                ((MmioRead32(mUart + 0x94) & 0xff) << 8);
  mEfrReadback = MmioRead32(mUart + 0x98) & 0xff;
  MmioWrite32(mUart + 0x9c, 0);
  if (mBaudDivisor != 1 || mEfrReadback != 0x10) return EFI_DEVICE_ERROR;
  MmioWrite32(mUart + 0x28, 224); MmioWrite32(mUart + 0x2c, 111);
  MmioWrite32(mUart + 0x54, 0x77); MmioWrite32(mUart + 0x58, 1);
  MmioWrite32(mUart + 0x08, 7);
  /* Receive path and FIFO are ready before power-on, including startup bytes. */
  Power(Present());
  mLastPresent = mPowered;
  return EFI_SUCCESS;
}

STATIC VOID Emit(VOID *Context, DK_U16 Scan, DK_U16 Unicode, DK_U8 Mods, DK_U8 Toggles) {
  EFI_KEY_DATA Key;
  UINTN Next = (mWrite + 1) % QUEUE_SIZE, NNext = (mNWrite + 1) % QUEUE_SIZE;
  STATIC CONST UINT32 ShiftBits[8] = {EFI_LEFT_CONTROL_PRESSED,EFI_LEFT_SHIFT_PRESSED,
    EFI_LEFT_ALT_PRESSED,EFI_LEFT_LOGO_PRESSED,EFI_RIGHT_CONTROL_PRESSED,
    EFI_RIGHT_SHIFT_PRESSED,EFI_RIGHT_ALT_PRESSED,EFI_RIGHT_LOGO_PRESSED};
  UINTN I;
  (VOID)Context;
  ++mKeyEvents;
  ZeroMem(&Key,sizeof(Key)); Key.Key.ScanCode = Scan; Key.Key.UnicodeChar = Unicode;
  Key.KeyState.KeyShiftState = EFI_SHIFT_STATE_VALID;
  for (I = 0; I < 8; ++I) if (Mods & (1U << I)) Key.KeyState.KeyShiftState |= ShiftBits[I];
  Key.KeyState.KeyToggleState = EFI_TOGGLE_STATE_VALID | (Toggles & 7);
  if (Next != mRead) { mQueue[mWrite] = Key; mWrite = Next; }
  if (NNext != mNRead) { mNotifyQueue[mNWrite] = Key; mNWrite = NNext; gBS->SignalEvent(mNotifyEvent); }
}

STATIC VOID DrawStatus(VOID) {
#ifdef MTK_POGO_DIAGNOSTICS
  CHAR8 A[192], B[192]; UINTN I, Pos;
  if (!mShowDiagnostics) return;
  UINT64 Now = NowMs();
  if (mPainted && Now - mLastDrawMs < 500) return;
  mPainted = TRUE; mLastDrawMs = Now;
  AsciiSPrint(A,sizeof(A),"T %08x C %08x RX %08x ER %08x PK %08x KY %08x RD %08x LS %02x",
              mTicks,mPollCalls,mRxBytes,mRxErrors,mPackets,mKeyEvents,mKeyReads,mLastLsr);
  Pos = AsciiSPrint(B,sizeof(B),"RAW ");
  for (I = 0; I < 16; ++I)
    Pos += AsciiSPrint(B + Pos,sizeof(B) - Pos,"%02x ",mRaw[(mRxBytes + I) % 16]);
  AsciiSPrint(B + Pos,sizeof(B) - Pos,"D %u PWR %u Q %u",Present(),mPowered,
              (UINT32)((mWrite + QUEUE_SIZE - mRead) % QUEUE_SIZE));
  mFooterResult = DockDrawStatus(mDisplay,A,B,(UINT32)((Now / 500) & 1));
#endif
}

STATIC VOID Receive(VOID) {
  UINTN I;
  UINT32 Lsr;
  UINT8 Byte;
  UINT64 Now;
  BOOLEAN Attached;
  if (mExited) return;
  ++mPollCalls;
  Attached = Present();
  if (Attached != mLastPresent) { ++mDockChanges; mLastPresent = Attached; }
  if (Attached != mPowered) { Power(Attached); DockKeysReset(&mKeys); }
  if (!mPowered) { if (mPollCalls % 100 == 0) DrawStatus(); return; }
  Now = NowMs();
  for (I = 0; I < 128; ++I) {
    Lsr = MmioRead32(mUart + 0x14);
    mLastLsr = Lsr;
    if (!(Lsr & 1)) break;
    Byte = (UINT8)MmioRead32(mUart);
    if (mRxBytes == 0) mFirstRxMs = Now;
    mLastRxMs = Now;
    mRaw[mRxBytes % 16] = Byte; ++mRxBytes;
    if (Lsr & 0x1e) { ++mRxErrors; mKeys.Count = 0; continue; }
    { UINT64 Before = mKeys.Reports;
      DockKeysFeed(&mKeys,Byte,Now,Emit,NULL);
      if (mKeys.Reports != Before) ++mPackets;
    }
  }
  DockKeysTick(&mKeys,Now,Emit,NULL);
  if (mPollCalls % 100 == 0) DrawStatus();
}

STATIC VOID EFIAPI Poll(EFI_EVENT Event, VOID *Context) {
  (VOID)Event; (VOID)Context;
  if (mExited) return;
  ++mTicks;
  Receive();
}

/* This bring-up check uses the established text console and busy-wait Stall,
   so missing timer callbacks or a rejected framebuffer cannot hide all output. */
STATIC VOID EFIAPI ReadyCheck(EFI_EVENT Event, VOID *Context) {
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  UINTN TableKey;
  (VOID)Context;
  gBS->CloseEvent(Event); mReadyEvent = NULL;
  if (!mAcpiInstalled && !mExited) {
    if (!EFI_ERROR(gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi)) && Acpi != NULL) {
      if (!EFI_ERROR(Acpi->InstallAcpiTable(Acpi, (VOID *)mPogoDockAml, sizeof(mPogoDockAml), &TableKey))) {
        mAcpiInstalled = TRUE;
      }
    }
  }
#ifdef MTK_POGO_DIAGNOSTICS
  CHAR16 Line[240]; UINTN I, J, Pos; EFI_TPL Old;
  if (!mShowDiagnostics) return;
  if (mExited || gST->ConOut == NULL) return;
  gST->ConOut->OutputString(gST->ConOut,L"\r\nP13001L R14 INPUT CHECK (4 seconds)\r\n");
  DrawStatus();
  UnicodeSPrint(Line,sizeof(Line),L"FB %lx W %u H %u P %u DRAW %d BANKS %u\r\n",
    mDisplay->FrameBuffer,mDisplay->Width,mDisplay->Height,mDisplay->Stride,mFooterResult,mDisplay->MemoryCount);
  gST->ConOut->OutputString(gST->ConOut,Line);
  if (mDisplay->MemoryCount) {
    UnicodeSPrint(Line,sizeof(Line),L"RAM0 %lx SIZE %lx\r\n",mDisplay->Memory[0].Base,mDisplay->Memory[0].Size);
    gST->ConOut->OutputString(gST->ConOut,Line);
  }
  for (I = 0; I < 4; ++I) {
    for (J = 0; J < 100; ++J) {
      Old = gBS->RaiseTPL(TPL_NOTIFY); Receive(); gBS->RestoreTPL(Old);
      gBS->Stall(10000);
    }
    UnicodeSPrint(Line,sizeof(Line),L"R14 T %08x C %08x RX %08x ER %08x PK %08x KY %08x LS %02x\r\n",
      mTicks,mPollCalls,mRxBytes,mRxErrors,mPackets,mKeyEvents,mLastLsr);
    gST->ConOut->OutputString(gST->ConOut,Line);
  }
  Pos = UnicodeSPrint(Line,sizeof(Line),L"R14 T %x C %x RX %x ER %x PK %x KY %x DRAW %d D %u W %u H %u P %u RAW ",
    mTicks,mPollCalls,mRxBytes,mRxErrors,mPackets,mKeyEvents,mFooterResult,Present(),
    mDisplay->Width,mDisplay->Height,mDisplay->Stride);
  for (I = 0; I < 16; ++I)
    Pos += UnicodeSPrint(Line + Pos,sizeof(Line) - Pos * sizeof(CHAR16),L"%02x ",mRaw[(mRxBytes + I) % 16]);
  SetStatus(Line); /* startup.nsh repeats the result after Shell clears its screen. */
#endif
}

STATIC VOID EFIAPI WaitKey(EFI_EVENT Event, VOID *Context) {
  (VOID)Context;
  Receive();
  if (mRead != mWrite) gBS->SignalEvent(Event);
}

STATIC EFI_STATUS EFIAPI ResetEx(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This, BOOLEAN Extended) {
  EFI_TPL Old = gBS->RaiseTPL(TPL_NOTIFY);
  (VOID)This; (VOID)Extended;
  mRead = mWrite = mNRead = mNWrite = 0; DockKeysReset(&mKeys);
  gBS->RestoreTPL(Old); return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Reset(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, BOOLEAN Extended) {
  (VOID)This; return ResetEx(&mInputEx,Extended);
}
STATIC EFI_STATUS EFIAPI ReadEx(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This, EFI_KEY_DATA *Key) {
  EFI_TPL Old;
  (VOID)This;
  if (Key == NULL) return EFI_INVALID_PARAMETER;
  Old = gBS->RaiseTPL(TPL_NOTIFY);
  Receive();
  if (mRead == mWrite) { gBS->RestoreTPL(Old); return EFI_NOT_READY; }
  *Key = mQueue[mRead]; mRead = (mRead + 1) % QUEUE_SIZE;
  ++mKeyReads;
  gBS->RestoreTPL(Old); return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI ReadKey(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, EFI_INPUT_KEY *Key) {
  EFI_KEY_DATA Data; EFI_STATUS Status;
  (VOID)This;
  if (Key == NULL) return EFI_INVALID_PARAMETER;
  Status = ReadEx(&mInputEx,&Data); if (!EFI_ERROR(Status)) *Key = Data.Key;
  return Status;
}
STATIC EFI_STATUS EFIAPI SetState(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This, EFI_KEY_TOGGLE_STATE *State) {
  EFI_TPL Old;
  (VOID)This;
  if (State == NULL) return EFI_INVALID_PARAMETER;
  if (!(*State & EFI_TOGGLE_STATE_VALID)) return EFI_UNSUPPORTED;
  Old = gBS->RaiseTPL(TPL_NOTIFY); mKeys.Toggles = *State & 7; gBS->RestoreTPL(Old);
  return EFI_SUCCESS;
}
STATIC BOOLEAN Matches(CONST EFI_KEY_DATA *Pattern, CONST EFI_KEY_DATA *Key) {
  return Pattern->Key.ScanCode == Key->Key.ScanCode && Pattern->Key.UnicodeChar == Key->Key.UnicodeChar &&
    (!(Pattern->KeyState.KeyShiftState & EFI_SHIFT_STATE_VALID) || Pattern->KeyState.KeyShiftState == Key->KeyState.KeyShiftState) &&
    (!(Pattern->KeyState.KeyToggleState & EFI_TOGGLE_STATE_VALID) || Pattern->KeyState.KeyToggleState == Key->KeyState.KeyToggleState);
}
STATIC VOID EFIAPI NotifyKeys(EFI_EVENT Event, VOID *Context) {
  EFI_KEY_DATA Key; EFI_TPL Old; UINTN I;
  (VOID)Event; (VOID)Context;
  for (;;) {
    Old = gBS->RaiseTPL(TPL_NOTIFY);
    if (mNRead == mNWrite) { gBS->RestoreTPL(Old); break; }
    Key = mNotifyQueue[mNRead]; mNRead = (mNRead + 1) % QUEUE_SIZE;
    gBS->RestoreTPL(Old);
    for (I = 0; I < NOTIFY_SIZE; ++I)
      if (mNotifies[I].Active && Matches(&mNotifies[I].Key,&Key)) mNotifies[I].Function(&Key);
  }
}
STATIC EFI_STATUS EFIAPI RegisterNotify(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This, EFI_KEY_DATA *Key,
                                       EFI_KEY_NOTIFY_FUNCTION Function, VOID **Handle) {
  UINTN I; EFI_TPL Old;
  (VOID)This;
  if (Key == NULL || Function == NULL || Handle == NULL) return EFI_INVALID_PARAMETER;
  Old = gBS->RaiseTPL(TPL_NOTIFY);
  for (I = 0; I < NOTIFY_SIZE; ++I)
    if (mNotifies[I].Active && mNotifies[I].Function == Function &&
        mNotifies[I].Key.Key.ScanCode == Key->Key.ScanCode &&
        mNotifies[I].Key.Key.UnicodeChar == Key->Key.UnicodeChar &&
        mNotifies[I].Key.KeyState.KeyShiftState == Key->KeyState.KeyShiftState &&
        mNotifies[I].Key.KeyState.KeyToggleState == Key->KeyState.KeyToggleState) {
      *Handle = &mNotifies[I]; gBS->RestoreTPL(Old); return EFI_SUCCESS;
    }
  for (I = 0; I < NOTIFY_SIZE; ++I) if (!mNotifies[I].Active) {
    mNotifies[I].Key = *Key; mNotifies[I].Function = Function; mNotifies[I].Active = TRUE;
    *Handle = &mNotifies[I]; gBS->RestoreTPL(Old); return EFI_SUCCESS;
  }
  gBS->RestoreTPL(Old); return EFI_OUT_OF_RESOURCES;
}
STATIC EFI_STATUS EFIAPI UnregisterNotify(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *This, VOID *Handle) {
  UINTN I; EFI_TPL Old;
  (VOID)This;
  Old = gBS->RaiseTPL(TPL_NOTIFY);
  for (I = 0; I < NOTIFY_SIZE; ++I) if (Handle == &mNotifies[I] && mNotifies[I].Active) {
    mNotifies[I].Active = FALSE; gBS->RestoreTPL(Old); return EFI_SUCCESS;
  }
  gBS->RestoreTPL(Old); return EFI_INVALID_PARAMETER;
}
STATIC VOID EFIAPI ExitBoot(EFI_EVENT Event, VOID *Context) {
  (VOID)Event; (VOID)Context; mExited = TRUE; gBS->SetTimer(mPoll,TimerCancel,0);
}

/* Read-only diagnostic snapshot. Do not consume UART data or clear its FIFO. */
STATIC EFI_STATUS EFIAPI Snapshot(P13001L_POGO_STATE *State) {
  EFI_TPL Old;
  UINTN I;
  if (State == NULL) return EFI_INVALID_PARAMETER;
  if (mExited) return EFI_NOT_READY;
  Old = gBS->RaiseTPL(TPL_NOTIFY);
  ZeroMem(State,sizeof(*State));
  State->Polls = mPollCalls; State->TimerPolls = mTicks;
  State->RxBytes = mRxBytes; State->RxErrors = mRxErrors;
  State->Packets = mPackets; State->Emitted = mKeyEvents; State->Reads = mKeyReads;
  State->Lsr = mLastLsr; State->Present = mLastPresent; State->Powered = mPowered;
  State->DockChanges = mDockChanges; State->PowerChanges = mPowerChanges;
  State->Queued = (UINT32)((mWrite + QUEUE_SIZE - mRead) % QUEUE_SIZE);
  State->Partial = mKeys.Count; State->Modifiers = mKeys.Modifiers; State->Repeat = mKeys.Repeat;
  State->RxMux = PinMode(mRxPin);
  State->ClockGated = (MmioRead32(mInfra + 0x90) >> 24) & 1;
  State->Lcr = MmioRead32(mUart + 0x0c); State->Dma = MmioRead32(mUart + 0x4c);
  State->Feature = MmioRead32(mUart + 0x9c);
  State->Divisor = mBaudDivisor; State->Efr = mEfrReadback;
  State->AgeMs = (UINT32)(NowMs() - mStartMs);
  State->FirstRxMs = mRxBytes ? (UINT32)(mFirstRxMs - mStartMs) : 0xffffffffU;
  State->SilentMs = mRxBytes ? (UINT32)(NowMs() - mLastRxMs) : State->AgeMs;
  State->TxMux = PinMode(mTxPin);
  State->RxIes = (MmioRead32(mRxIesAddress) >> mRxIesBit) & 1;
  State->PowerOut = (MmioRead32(mGpio + 0x100 + (mPowerPin / 32) * 0x10) >> (mPowerPin % 32)) & 1;
  for (I = 0; I < 16; ++I) State->Raw[I] = mRaw[(mRxBytes + I) % 16];
  gBS->RestoreTPL(Old);
  return EFI_SUCCESS;
}
STATIC P13001L_POGO_DIAG mDiag = {1,sizeof(P13001L_POGO_STATE),Snapshot};

EFI_STATUS EFIAPI PogoKeyboardEntry(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  EFI_STATUS Status; EFI_HANDLE Handle = NULL; CHAR16 Message[128]; VOID *Hob;
  (VOID)ImageHandle; (VOID)SystemTable;
  Status = ReadConfiguration();
  if (EFI_ERROR(Status)) {
    UnicodeSPrint(Message,sizeof(Message),L"unavailable: device-tree configuration %r",Status);
    SetStatus(Message); return Status;
  }
  Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  mDisplay = GET_GUID_HOB_DATA(Hob);
  Status = HardwareInit();
  if (EFI_ERROR(Status)) {
    UnicodeSPrint(Message,sizeof(Message),L"init %r; RX %u/%u/%u TX %u/%u/%u",Status,
      mRxModes[0],mRxModes[1],mRxModes[2],mTxModes[0],mTxModes[1],mTxModes[2]);
    SetStatus(Message); return Status;
  }
  DockKeysReset(&mKeys);
  mInput.Reset = Reset; mInput.ReadKeyStroke = ReadKey;
  mInputEx.Reset = ResetEx; mInputEx.ReadKeyStrokeEx = ReadEx; mInputEx.SetState = SetState;
  mInputEx.RegisterKeyNotify = RegisterNotify; mInputEx.UnregisterKeyNotify = UnregisterNotify;
  Status = gBS->CreateEvent(EVT_NOTIFY_WAIT,TPL_NOTIFY,WaitKey,NULL,&mInput.WaitForKey);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->CreateEvent(EVT_NOTIFY_WAIT,TPL_NOTIFY,WaitKey,NULL,&mInputEx.WaitForKeyEx);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,NotifyKeys,NULL,&mNotifyEvent);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->CreateEvent(EVT_TIMER | EVT_NOTIFY_SIGNAL,TPL_NOTIFY,Poll,NULL,&mPoll);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,ExitBoot,NULL,&gEfiEventExitBootServicesGuid,&mExitEvent);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->SetTimer(mPoll,TimerPeriodic,50000);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,ReadyCheck,NULL,
      &gEfiEventReadyToBootGuid,&mReadyEvent);
  if (EFI_ERROR(Status)) goto Fail;
  Status = gBS->InstallMultipleProtocolInterfaces(&Handle,&gEfiDevicePathProtocolGuid,&mPath,
      &gEfiSimpleTextInProtocolGuid,&mInput,&gEfiSimpleTextInputExProtocolGuid,&mInputEx,
      &mDiagGuid,&mDiag,NULL);
  if (EFI_ERROR(Status)) goto Fail;
  UnicodeSPrint(Message,sizeof(Message),L"ready UART2 115200; RX GPIO%u; dock %s",mRxPin,mPowered ? L"attached" : L"absent");
  SetStatus(Message);
  DEBUG((DEBUG_INFO,"P13001L pogo: %s\n",Message));
  return EFI_SUCCESS;
Fail:
  if (mReadyEvent != NULL) gBS->CloseEvent(mReadyEvent);
  if (mPoll != NULL) gBS->CloseEvent(mPoll);
  if (mExitEvent != NULL) gBS->CloseEvent(mExitEvent);
  if (mNotifyEvent != NULL) gBS->CloseEvent(mNotifyEvent);
  if (mInputEx.WaitForKeyEx != NULL) gBS->CloseEvent(mInputEx.WaitForKeyEx);
  if (mInput.WaitForKey != NULL) gBS->CloseEvent(mInput.WaitForKey);
  UnicodeSPrint(Message,sizeof(Message),L"protocol setup %r",Status); SetStatus(Message);
  return Status;
}
