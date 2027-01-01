/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * P13001L private-test CDC ACM device. PIO only; bounded queues and polling.
 * Bound ONLY to SimpleTextInOutSerial. Debug UART and pogo remain independent.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/SerialPortLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include "BootInfo.h"
#include "UsbConsoleDiag.h"
#include "UsbConsoleRaw.h"
#include "UsbConsoleLease.h"
#include "UsbConsoleHostHandoff.h"
#include "UsbBoard.h"
#include "CdcControl.h"
#include "UsbCdcHandoff.h"
#include "UsbCdcDetach.h"

extern EFI_GUID gP13001LBootInfoHobGuid;
STATIC EFI_GUID mDiagGuid=P13001L_USB_DIAG_GUID;
STATIC EFI_GUID mRawGuid=P13001L_USB_RAW_GUID;
STATIC EFI_GUID mLeaseGuid=P13001L_USB_LEASE_GUID;
STATIC EFI_GUID mHostHandoffGuid=P13001L_USB_HOST_HANDOFF_GUID;
STATIC EFI_HANDLE mDiagHandle;
STATIC EFI_EVENT mTimer, mExit;
STATIC USB_BOARD mBoard;
STATIC CDC_CONTROL mControl;
STATIC P13001L_USB_SNAPSHOT mStats;
STATIC BOOLEAN mBusy, mStopped, mStarted, mNotify, mTxZlp;
STATIC BOOLEAN mRawActive, mConsoleWaitDtr, mPaused;
STATIC EFI_STATUS EFIAPI LeasePause(VOID);
STATIC EFI_STATUS EFIAPI LeaseResumeRestored(VOID);
STATIC P13001L_USB_LEASE mLease;
STATIC EFI_STATUS EFIAPI HostAcquire(VOID);
STATIC EFI_STATUS EFIAPI HostRestore(P13001L_USB_RESTORE_GUARD Guard,VOID *Context);
STATIC P13001L_USB_HOST_HANDOFF mHostHandoffProtocol;
STATIC P13_CDC_HANDOFF mHostHandoff;
STATIC BOOLEAN mHostHandoffActive;
STATIC P13001L_USB_RESTORE_GUARD mRestoreGuard;
STATIC VOID *mRestoreContext;
STATIC int HandoffPause(VOID *Context);
STATIC int HandoffDetach(VOID *Context);
STATIC int HandoffSafe(VOID *Context);
STATIC int HandoffReinitialize(VOID *Context);
STATIC int HandoffResume(VOID *Context);
STATIC P13001L_USB_RAW mRaw;
STATIC EFI_STATUS EFIAPI RawAcquire(VOID);
STATIC UINTN EFIAPI RawRead(VOID *Buffer,UINTN Length);
STATIC UINTN EFIAPI RawWrite(CONST VOID *Buffer,UINTN Length);
STATIC BOOLEAN EFIAPI RawConnected(VOID);
STATIC VOID EFIAPI RawRelease(BOOLEAN Success);
STATIC UINT8 mTx[65536], mRx[4096];
STATIC UINT32 mTxHead, mTxTail, mRxHead, mRxTail;
typedef enum { EpIdle, EpTx, EpStatusOut, EpStatusIn, EpLine, EpArmIn } EP0_STATE;
STATIC EP0_STATE mEp0;

STATIC UINT8 R8(UINTN R) { return MmioRead8(mBoard.Controller+R); }
STATIC UINT16 R16(UINTN R) { return MmioRead16(mBoard.Controller+R); }
STATIC VOID W8(UINTN R,UINT8 V) { MmioWrite8(mBoard.Controller+R,V); }
STATIC VOID W16(UINTN R,UINT16 V) { MmioWrite16(mBoard.Controller+R,V); }
STATIC VOID Modify(UINTN R,UINT32 Clear,UINT32 Set) { MmioWrite32(R,(MmioRead32(R)&~Clear)|Set); }
STATIC VOID Select(UINT8 Ep) { W8(0x0e,Ep); }
STATIC VOID FifoRead(UINT8 Ep,UINT8 *P,UINTN N) { while (N--) *P++=R8(0x20+4*Ep); }
STATIC VOID FifoWrite(UINT8 Ep,CONST UINT8 *P,UINTN N) { while (N--) W8(0x20+4*Ep,*P++); }

STATIC VOID ConfigureEndpoints(VOID) {
  UINT16 Packet=mControl.HighSpeed ? 512 : 64;
  Select(1);
  W8(0x62,1); W16(0x64,8); // Notification: 16 bytes at FIFO byte 64.
  W16(0x10,16); W16(0x12,0x2048); W16(0x12,0x2048);
  Select(2);
  W8(0x62,6); W16(0x64,10); // Bulk IN: 512 bytes at FIFO byte 80.
  W8(0x63,6); W16(0x66,74); // Bulk OUT: 512 bytes at FIFO byte 592.
  W16(0x10,Packet); W16(0x14,Packet);
  W16(0x12,0x2048); W16(0x12,0x2048); // TX MODE, clear toggle, flush.
  W16(0x16,0x0090); W16(0x16,0x0090); // RX clear toggle, flush.
  Select(0);
}

STATIC VOID CompleteControl(VOID) {
  UINT8 Mask=(UINT8)mControl.Value;
  CDC_ACTION Action=CdcComplete(&mControl);
  if (Action==CdcAddress) W8(0,mControl.Address);
  if (Action==CdcConfigure) { ConfigureEndpoints(); mNotify=TRUE; mRxHead=mRxTail=0; }
  if (Action==CdcControlLines) {
    mNotify=TRUE;
    if (!(mControl.ControlLines&1)) {
      mConsoleWaitDtr=FALSE; mRxHead=mRxTail=0;
      Select(2); W16(0x16,0x10); Select(0); // Flush stale data, retain data toggle.
    }
  }
  if (Action==CdcClearHalt || Action==CdcSetHalt) {
    Select(Mask==1 ? 1 : 2);
    if (Mask==4) W16(0x16,Action==CdcSetHalt ? 0x20 : 0x90);
    else W16(0x12,Action==CdcSetHalt ? 0x2010 : 0x2048);
    Select(0);
  }
}

STATIC VOID Ep0Packet(UINT16 Ack) {
  UINT8 Packet[64]; BOOLEAN Last;
  UINTN N=CdcNextPacket(&mControl,Packet,&Last);
  FifoWrite(0,Packet,N);
  ++mStats.Ep0Packets; mStats.Ep0Bytes+=(UINT32)N;
  W16(0x12,(UINT16)(Ack|2|(Last ? 8 : 0)));
  mEp0=Last ? EpStatusOut : EpTx;
}

STATIC VOID Ep0Poll(BOOLEAN Interrupt) {
  UINT16 Csr, Count;
  UINT8 Data[64];
  CDC_REPLY Reply;
  Select(0); Csr=R16(0x12);
  if (Csr&8) return; // DATAEND: hardware is still completing the status stage.
  if (Csr&4) { W16(0x12,0); mEp0=EpIdle; mControl.Action=CdcNoAction; Csr=R16(0x12); }
  if (Csr&0x10) {
    W16(0x12,0x80); mEp0=EpIdle; mControl.Action=CdcNoAction; Csr=R16(0x12);
  }
  // MTK EP0 shares FIFO direction state. Acknowledge SETUP and let RXPKTRDY
  // clear BEFORE filling an IN response, as in the vendor musb_read_setup().
  // If turnaround is delayed, retry on the next bounded poll rather than spin.
  if (mEp0==EpArmIn) {
    if (!(Csr&1)) Ep0Packet(0);
    else ++mStats.Ep0ArmWait;
    return;
  }
  if (mEp0==EpStatusIn && Interrupt) { CompleteControl(); mEp0=EpIdle; }
  if (mEp0==EpStatusOut && Interrupt) mEp0=EpIdle;
  if (mEp0==EpTx && !(Csr&2) && Interrupt) { Ep0Packet(0); return; }
  if (!(Csr&1)) return;
  Count=R16(0x18);
  if (Count>64) { ++mStats.Stalls; W16(0x12,0x168); mEp0=EpIdle; return; }
  FifoRead(0,Data,Count);
  if (mEp0==EpLine) {
    if (CdcReceiveLine(&mControl,Data,Count)) { W16(0x12,0x48); mEp0=EpStatusIn; }
    else { ++mStats.Stalls; W16(0x12,0x68); mEp0=EpIdle; }
    return;
  }
  if (Count==0) { W16(0x12,0x40); mEp0=EpIdle; return; }
  if (Count!=8) { ++mStats.Stalls; W16(0x12,0x68); mEp0=EpIdle; return; }
  ++mStats.Setups; CopyMem(mStats.LastSetup,Data,8);
  Reply=CdcSetup(&mControl,Data);
  switch (Reply) {
  case CdcDataIn:
    W16(0x12,0x40); ++mStats.Ep0Acks; mEp0=EpArmIn;
    if (!(R16(0x12)&1)) Ep0Packet(0);
    break;
  case CdcDataOut: W16(0x12,0x40); mEp0=EpLine; break;
  case CdcStatus: W16(0x12,0x48); mEp0=EpStatusIn; break;
  default: ++mStats.Stalls; W16(0x12,0x68); mEp0=EpIdle; break;
  }
}

STATIC VOID Pump(VOID) {
  UINT8 Usb, Data[512]; UINT16 Tx, Rx, Csr, Count, I;
  if (!mStarted || mBusy || mStopped || mPaused) return;
  mBusy=TRUE; ++mStats.Polls;
  Usb=R8(0x0a); Tx=R16(2); Rx=R16(4);
  // MTK MUSB status registers are write-one-to-clear, not generic read-to-clear.
  W8(0x0a,Usb); W16(2,Tx); W16(4,Rx);
  if (Usb&4) {
    ++mStats.Resets; CdcReset(&mControl,(BOOLEAN)((R8(1)&0x10)!=0)); mTxZlp=FALSE;
    W8(0,0); mEp0=EpIdle; mRxHead=mRxTail=0; ConfigureEndpoints();
  }
  if (Usb&0x20) { // Cable disconnect: discard pending input, retain output backlog.
    mControl.Configuration=0; mControl.ControlLines=0; mRxHead=mRxTail=0; mTxZlp=FALSE;
  }
  Ep0Poll((BOOLEAN)((Tx&1)!=0));
  if (mControl.Configuration) {
    Select(2); Csr=R16(0x16);
    if ((Csr&1) && !(mControl.Halt&4)) {
      Count=R16(0x18);
      if (Count<=sizeof(Data) && Count<=sizeof(mRx)-(mRxHead-mRxTail)) {
        FifoRead(2,Data,Count);
        for (I=0; I<Count; ++I) {
          if (mRxHead-mRxTail<sizeof(mRx)) { mRx[mRxHead%sizeof(mRx)]=Data[I]; ++mRxHead; }
          else ++mStats.RxDropped;
        }
        mStats.RxBytes+=Count; W16(0x16,0);
      } else if (Count>sizeof(Data)) { ++mStats.RxDropped; W16(0x16,0x90); }
      // A full software queue leaves RXPKTRDY set. MUSB NAKs further OUT
      // transactions until the consumer frees room, making file transfer lossless.
    }
    if ((mControl.ControlLines&1) && !(mControl.Halt&2) && (mTxHead!=mTxTail || mTxZlp)) {
      Csr=R16(0x12);
      if (!(Csr&1)) {
        Count=(UINT16)((mTxHead-mTxTail)>(mControl.HighSpeed ? 512U : 64U) ?
                      (mControl.HighSpeed ? 512U : 64U) : (mTxHead-mTxTail));
        for (I=0; I<Count; ++I) Data[I]=mTx[(mTxTail+I)%sizeof(mTx)];
        FifoWrite(2,Data,Count); W16(0x12,0x2001);
        mTxTail+=Count; mStats.TxBytes+=Count;
        // Terminate an exact-maxpacket burst so usbser can complete its read URB.
        mTxZlp=(BOOLEAN)(Count==(mControl.HighSpeed ? 512 : 64));
      }
    }
    if (mNotify && !(mControl.Halt&1)) {
      STATIC CONST UINT8 Notification[10]={0xa1,0x20,0,0,0,0,2,0,3,0};
      Select(1);
      if (!(R16(0x12)&1)) { FifoWrite(1,Notification,10); W16(0x12,0x2001); mNotify=FALSE; }
    }
  }
  Select(0); mBusy=FALSE;
}

STATIC VOID EFIAPI Timer(EFI_EVENT Event,VOID *Context) { (VOID)Event; (VOID)Context; Pump(); }
STATIC VOID EFIAPI Exit(EFI_EVENT Event,VOID *Context) {
  (VOID)Event; (VOID)Context;
  mStopped=TRUE;
  if (mStarted && !mPaused) { W8(1,(UINT8)(R8(1)&~0x40)); W16(6,0); W16(8,0); W8(0x0b,0); }
}

STATIC EFI_STATUS HardwareStart(VOID) {
  UINT32 Pll;
  mStats.Stage=2;
  // Clock IDs 34/29/13 were matched against stock clk-mt6789*.ko tables.
  // Restore USBPLL power, isolation, enable and reset only. Preserve frequency.
  Pll=MmioRead32(mBoard.Apmixed+0x3c4);
  if ((Pll&0x3fffff)==0) return EFI_NOT_READY;
  Modify(mBoard.Apmixed+0x3cc,0,1); MicroSecondDelay(1);
  Modify(mBoard.Apmixed+0x3cc,2,0); MicroSecondDelay(1);
  Modify(mBoard.Apmixed+0x3cc,0,4); MicroSecondDelay(20);
  Modify(mBoard.Apmixed+0x3c4,0,BIT23);
  MmioWrite32(mBoard.Top+0xa8,BIT31); MmioWrite32(mBoard.Top+8,BIT8);
  MmioWrite32(mBoard.Infra+0xa8,BIT1);
  MicroSecondDelay(10);
  if ((MmioRead32(mBoard.Infra+0xac)&BIT1) || (MmioRead32(mBoard.Top+0xa0)&BIT31)) return EFI_DEVICE_ERROR;
  mStats.Stage=3;
  // TPHY v2 USB2 COM bank; retain inherited per-unit eFuse/eye calibration.
  Modify(mBoard.Phy+0x68,BIT26|BIT18,0x10);
  Modify(mBoard.Phy+0x6c,BIT16,0);
  Modify(mBoard.Phy,0,BIT5);
  Modify(mBoard.Phy+0x14,BIT11,0);
  Modify(mBoard.Phy+0x20,BIT9|BIT8,0);
  Modify(mBoard.Phy+0x68,0,BIT18);
  Modify(mBoard.Phy+0x68,BIT3,0);
  Modify(mBoard.Phy+0x68,0,BIT3); MicroSecondDelay(30);
  Modify(mBoard.Phy+0x68,BIT18|BIT3,0);
  Modify(mBoard.Phy+0x68,BIT26|BIT23|BIT21|BIT20|BIT19|BIT18|BIT17|0x3c00|BIT7|BIT6|0x30|BIT2,0);
  Modify(mBoard.Phy+0x18,BIT23, BIT20);
  // Force B-device ID only. Never enable host VBUS or change charger/PMIC rails.
  Modify(mBoard.Phy+0x6c,BIT16|BIT4,BIT9|BIT1|BIT5|BIT2);
  MicroSecondDelay(800);
  mStats.Stage=4;
  mStats.HwVersion=R16(0x6c);
  if (mStats.HwVersion==0 || mStats.HwVersion==0xffff) return EFI_DEVICE_ERROR;
  // Detach inherited LK gadget. Mask level-1 interrupt delivery; use PIO only.
  W8(1,0); MmioWrite32(mBoard.Controller+0xa4,0);
  W16(6,0); W16(8,0); W8(0x0b,0);
  // DMA channels are 0x10 apart, control at channel base + 4.
  { UINTN Channel; for (Channel=0; Channel<8; ++Channel) W16(0x204+Channel*0x10,0); }
  MicroSecondDelay(20000); // Let Windows observe a new USB device after fastboot.
  W16(0x74,(UINT16)(R16(0x74)|3)); MicroSecondDelay(10);
  W16(0x74,(UINT16)(R16(0x74)&~3U));
  MmioWrite32(mBoard.Controller+0xa4,0);
  W16(6,7); W16(8,4); W8(0x0b,0xf7); // Latch events for polling, L1 stays masked.
  W8(0x60,0); W8(0,0); W8(0x0f,0);
  W8(0x0a,0xff); W16(2,0xffff); W16(4,0xffff);
  CdcReset(&mControl,FALSE); ConfigureEndpoints(); mEp0=EpIdle;
  mStats.Stage=5;
  mStarted=TRUE; W8(1,0x60); // High-speed capable, soft-connect as a USB device.
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI Snapshot(P13001L_USB_SNAPSHOT *Out) {
  EFI_TPL Old;
  if (Out==NULL) return EFI_INVALID_PARAMETER;
  Old=gBS->RaiseTPL(TPL_NOTIFY);
  if (mPaused) {gBS->RestoreTPL(Old);return EFI_NOT_READY;}
  mStats.Configuration=mControl.Configuration; mStats.ControlLines=mControl.ControlLines;
  mStats.HighSpeed=mControl.HighSpeed; mStats.TxQueued=mTxHead-mTxTail; mStats.RxQueued=mRxHead-mRxTail;
  mStats.Ep0State=mEp0;
  if (mStarted && !mStopped) {
    mStats.Devctl=R8(0x60); mStats.Power=R8(1); Select(0); mStats.Csr0=R16(0x12);
    mStats.InfraGate=MmioRead32(mBoard.Infra+0xac); mStats.TopClock=MmioRead32(mBoard.Top+0xa0);
    mStats.PllControl=MmioRead32(mBoard.Apmixed+0x3cc);
    mStats.PhyDtm0=MmioRead32(mBoard.Phy+0x68); mStats.PhyDtm1=MmioRead32(mBoard.Phy+0x6c);
  }
  CopyMem(Out,&mStats,sizeof(*Out)); gBS->RestoreTPL(Old); return EFI_SUCCESS;
}
STATIC P13001L_USB_DIAG mDiag;

EFI_STATUS EFIAPI UsbConsoleConstructor(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  VOID *Hob; CONST MTK_BOOT_INFO *Info;
  EFI_STATUS Status;
  P13_CDC_HANDOFF_IO HandoffIo;
  (VOID)Image; (VOID)Table;
  mStats.Version=2; mStats.Size=sizeof(mStats); mStats.InitStatus=EFI_NOT_FOUND; mStats.Stage=1;
  Hob=GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  if (Hob!=NULL && GET_GUID_HOB_DATA_SIZE(Hob)==sizeof(*Info)) {
    Info=GET_GUID_HOB_DATA(Hob);
    if (Info->Magic==MTK_BOOT_INFO_MAGIC && Info->Version==MTK_BOOT_INFO_VERSION && Info->Size==sizeof(*Info)) {
      mStats.InitStatus=UsbReadBoard((CONST VOID *)(UINTN)Info->FdtAddress,Info->FdtSize,&mBoard);
      if (!EFI_ERROR(mStats.InitStatus)) {
        mStats.Controller=(UINT32)mBoard.Controller;
        mStats.InitStatus=HardwareStart();
      }
    } else mStats.InitStatus=EFI_COMPROMISED_DATA;
  }
  if (mStarted) {
    Status=gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,Exit,NULL,&gEfiEventExitBootServicesGuid,&mExit);
    if (!EFI_ERROR(Status)) Status=gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_NOTIFY,Timer,NULL,&mTimer);
    if (!EFI_ERROR(Status)) Status=gBS->SetTimer(mTimer,TimerPeriodic,20000); // 2 ms.
    if (EFI_ERROR(Status)) { mStats.InitStatus=Status; Exit(NULL,NULL); }
  }
  HandoffIo.context=NULL;HandoffIo.pause=HandoffPause;HandoffIo.detach=HandoffDetach;
  HandoffIo.safe_to_restore=HandoffSafe;HandoffIo.reinitialize=HandoffReinitialize;HandoffIo.resume=HandoffResume;
  if (!P13CdcHandoffInit(&mHostHandoff,&HandoffIo)) return EFI_DEVICE_ERROR;
  /* Construct exposed function pointers after relocation. Some DEBUG PE
   * conversions emit zero addends for static function-pointer initializers. */
  mDiag.Snapshot=Snapshot;
  mRaw.Version=1;mRaw.Size=sizeof(mRaw);mRaw.Acquire=RawAcquire;mRaw.Read=RawRead;
  mRaw.Write=RawWrite;mRaw.Connected=RawConnected;mRaw.Release=RawRelease;
  mLease.Version=1;mLease.Size=sizeof(mLease);mLease.Pause=LeasePause;mLease.ResumeRestored=LeaseResumeRestored;
  mHostHandoffProtocol.Version=1;mHostHandoffProtocol.Size=sizeof(mHostHandoffProtocol);
  mHostHandoffProtocol.Acquire=HostAcquire;mHostHandoffProtocol.Restore=HostRestore;
  // Diagnostics stay available even when admission/initialization fails.
  Status=gBS->InstallMultipleProtocolInterfaces(&mDiagHandle,&mDiagGuid,&mDiag,&mRawGuid,&mRaw,&mLeaseGuid,&mLease,NULL);
  if (!EFI_ERROR(Status)) {
    /* Keep the original three-interface install intact; publishing the
     * additional optional protocol must not disrupt existing diagnostics. */
    (VOID)gBS->InstallProtocolInterface(&mDiagHandle,&mHostHandoffGuid,EFI_NATIVE_INTERFACE,&mHostHandoffProtocol);
  }
  return EFI_SUCCESS;
}

RETURN_STATUS EFIAPI SerialPortInitialize(VOID) { return mStats.InitStatus; }
UINTN EFIAPI SerialPortWrite(UINT8 *Buffer,UINTN Length) {
  UINTN I; EFI_TPL Old;
  if (Buffer==NULL || mStopped || mPaused) return 0;
  Old=gBS->RaiseTPL(TPL_NOTIFY); if(mPaused) {gBS->RestoreTPL(Old);return 0;} Pump();
  for (I=0; I<Length; ++I) {
    if (mTxHead-mTxTail==sizeof(mTx)) { ++mTxTail; ++mStats.TxDropped; }
    mTx[mTxHead%sizeof(mTx)]=Buffer[I]; ++mTxHead;
  }
  Pump(); gBS->RestoreTPL(Old); return Length;
}
STATIC UINTN ReadBytes(UINT8 *Buffer,UINTN Length) {
  UINTN N=0; EFI_TPL Old;
  if (Buffer==NULL || mStopped || mPaused) return 0;
  Old=gBS->RaiseTPL(TPL_NOTIFY); if(mPaused) {gBS->RestoreTPL(Old);return 0;} Pump();
  while (N<Length && mRxHead!=mRxTail) { Buffer[N++]=mRx[mRxTail%sizeof(mRx)]; ++mRxTail; }
  gBS->RestoreTPL(Old); return N;
}
UINTN EFIAPI SerialPortRead(UINT8 *Buffer,UINTN Length) {
  if (mRawActive || mConsoleWaitDtr) return 0;
  return ReadBytes(Buffer,Length);
}
BOOLEAN EFIAPI SerialPortPoll(VOID) {
  BOOLEAN Ready; EFI_TPL Old;
  if (mStopped || mPaused) return FALSE;
  Old=gBS->RaiseTPL(TPL_NOTIFY); if(mPaused) {gBS->RestoreTPL(Old);return 0;} Pump(); Ready=(BOOLEAN)(!mRawActive && !mConsoleWaitDtr && mRxHead!=mRxTail);
  gBS->RestoreTPL(Old); return Ready;
}
RETURN_STATUS EFIAPI SerialPortSetControl(UINT32 Control) { (VOID)Control; return RETURN_UNSUPPORTED; }
RETURN_STATUS EFIAPI SerialPortGetControl(UINT32 *Control) {
  if (Control==NULL) return RETURN_INVALID_PARAMETER;
  *Control=(mRxHead==mRxTail ? EFI_SERIAL_INPUT_BUFFER_EMPTY : 0) |
           (mTxHead==mTxTail ? EFI_SERIAL_OUTPUT_BUFFER_EMPTY : 0);
  return RETURN_SUCCESS;
}

STATIC EFI_STATUS EFIAPI RawAcquire(VOID) {
  EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY);
  EFI_STATUS Status=EFI_SUCCESS;
  Pump();
  if (!mStarted || mStopped || mPaused || !mControl.Configuration || !(mControl.ControlLines&1)) Status=EFI_NOT_READY;
  else if (mRawActive || mConsoleWaitDtr) Status=EFI_ACCESS_DENIED;
  else {mRawActive=TRUE;mRxHead=mRxTail=0;}
  gBS->RestoreTPL(Old);return Status;
}
STATIC UINTN EFIAPI RawRead(VOID *Buffer,UINTN Length) {return mRawActive ? ReadBytes(Buffer,Length) : 0;}
STATIC UINTN EFIAPI RawWrite(CONST VOID *Buffer,UINTN Length) {return mRawActive ? SerialPortWrite((UINT8 *)Buffer,Length) : 0;}
STATIC BOOLEAN EFIAPI RawConnected(VOID) {
  BOOLEAN Connected;EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY);Pump();
  Connected=(BOOLEAN)(mStarted && !mStopped && !mPaused && mControl.Configuration && (mControl.ControlLines&1));
  gBS->RestoreTPL(Old);return Connected;
}
STATIC VOID EFIAPI RawRelease(BOOLEAN Success) {
  EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY);
  mRxHead=mRxTail=0;mRawActive=FALSE;
  mConsoleWaitDtr=(BOOLEAN)(!Success && mControl.Configuration && (mControl.ControlLines&1));
  if (mStarted && !mStopped && !mPaused) {Select(2);W16(0x16,0x10);Select(0);}
  gBS->RestoreTPL(Old);
}
STATIC EFI_STATUS EFIAPI LeasePause(VOID) {
  EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY); EFI_STATUS Status=EFI_SUCCESS;
  if (!mStarted || mStopped || mPaused) Status=EFI_NOT_READY;
  else if (mBusy || mRawActive || mTxZlp || mEp0!=EpIdle || mTxHead!=mTxTail || mRxHead!=mRxTail) Status=EFI_ACCESS_DENIED;
  else {
    UINT8 Previous=R8(0x0e); UINT16 TxCsr;
    Select(2); TxCsr=R16(0x12); Select(Previous);
    if (TxCsr&1U) Status=EFI_ACCESS_DENIED;
    else mPaused=TRUE;
  }
  gBS->RestoreTPL(Old); return Status;
}
STATIC EFI_STATUS EFIAPI LeaseResumeRestored(VOID) {
  EFI_TPL Old=gBS->RaiseTPL(TPL_NOTIFY); EFI_STATUS Status=EFI_SUCCESS;
  if (!mStarted || mStopped || !mPaused) Status=EFI_NOT_READY;
  else if (mHostHandoffActive||mHostHandoff.state!=P13_CDC_HANDOFF_IDLE) Status=EFI_ACCESS_DENIED;
  else mPaused=FALSE; /* Caller is responsible for restoring CDC hardware first. */
  gBS->RestoreTPL(Old); return Status;
}
STATIC int HandoffPause(VOID *Context) {(VOID)Context;return EFI_ERROR(LeasePause())?-1:0;}
STATIC int DetachValid(VOID *Context) {
  (VOID)Context;return mStarted&&!mStopped&&mPaused&&
   !(MmioRead32(mBoard.Infra+0xac)&BIT1)&&!(MmioRead32(mBoard.Top+0xa0)&BIT31);
}
STATIC uint8_t DetachRead8(VOID *Context,uint16_t Offset) {(VOID)Context;return R8(Offset);}
STATIC uint16_t DetachRead16(VOID *Context,uint16_t Offset) {(VOID)Context;return R16(Offset);}
STATIC uint32_t DetachRead32(VOID *Context,uint16_t Offset) {(VOID)Context;return MmioRead32(mBoard.Controller+Offset);}
STATIC void DetachWrite8(VOID *Context,uint16_t Offset,uint8_t Value) {(VOID)Context;W8(Offset,Value);}
STATIC void DetachWrite16(VOID *Context,uint16_t Offset,uint16_t Value) {(VOID)Context;W16(Offset,Value);}
STATIC void DetachWrite32(VOID *Context,uint16_t Offset,uint32_t Value) {(VOID)Context;MmioWrite32(mBoard.Controller+Offset,Value);}
STATIC void DetachBarrier(VOID *Context) {(VOID)Context;MemoryFence();}
STATIC int HandoffDetach(VOID *Context) {
  EFI_TPL Old;P13_CDC_DETACH_IO Io;int Detached;(VOID)Context;
  Io.context=NULL;Io.valid=DetachValid;Io.read8=DetachRead8;Io.read16=DetachRead16;Io.read32=DetachRead32;
  Io.write8=DetachWrite8;Io.write16=DetachWrite16;Io.write32=DetachWrite32;Io.barrier=DetachBarrier;
  Old=gBS->RaiseTPL(TPL_NOTIFY);
  Detached=P13CdcDetachDevice(&Io);gBS->RestoreTPL(Old);return Detached?0:-1;
}
STATIC int HandoffSafe(VOID *Context) {
  (VOID)Context;return mRestoreGuard?mRestoreGuard(mRestoreContext):0;
}
STATIC int HandoffReinitialize(VOID *Context) {
  EFI_STATUS Status;EFI_TPL Old;(VOID)Context;
  Old=gBS->RaiseTPL(TPL_NOTIFY);
  if (!mStarted||mStopped||!mPaused) {gBS->RestoreTPL(Old);return -1;}
  mTxHead=mTxTail=mRxHead=mRxTail=0;mTxZlp=FALSE;mNotify=FALSE;mConsoleWaitDtr=FALSE;
  gBS->RestoreTPL(Old);
  /* Timer and serial paths remain paused while HardwareStart runs. The host
   * owner must maintain exclusive access and the independent off guarantee. */
  Status=HardwareStart();return EFI_ERROR(Status)?-1:0;
}
STATIC int HandoffResume(VOID *Context) {
  EFI_TPL Old;int Failed=0;(VOID)Context;Old=gBS->RaiseTPL(TPL_NOTIFY);
  if (!mStarted||mStopped||!mPaused||mHostHandoff.state!=P13_CDC_HANDOFF_QUARANTINED) Failed=1;
  else mPaused=FALSE;
  gBS->RestoreTPL(Old);return Failed?-1:0;
}
STATIC EFI_STATUS EFIAPI HostAcquire(VOID) {
  EFI_TPL Old;int Acquired;
  Old=gBS->RaiseTPL(TPL_NOTIFY);
  if (mHostHandoffActive||mHostHandoff.state!=P13_CDC_HANDOFF_IDLE) {gBS->RestoreTPL(Old);return EFI_NOT_READY;}
  mHostHandoffActive=TRUE;gBS->RestoreTPL(Old);
  Acquired=P13CdcHandoffAcquire(&mHostHandoff);
  if (!Acquired&&mHostHandoff.state==P13_CDC_HANDOFF_IDLE) {
    Old=gBS->RaiseTPL(TPL_NOTIFY);mHostHandoffActive=FALSE;gBS->RestoreTPL(Old);
  }
  return Acquired?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
STATIC EFI_STATUS EFIAPI HostRestore(P13001L_USB_RESTORE_GUARD Guard,VOID *Context) {
  EFI_TPL Old;int Restored;
  if (!Guard||!mHostHandoffActive||mHostHandoff.state!=P13_CDC_HANDOFF_DETACHED) return EFI_NOT_READY;
  mRestoreGuard=Guard;mRestoreContext=Context;
  Restored=P13CdcHandoffRestore(&mHostHandoff);
  mRestoreGuard=NULL;mRestoreContext=NULL;
  if (Restored) {Old=gBS->RaiseTPL(TPL_NOTIFY);mHostHandoffActive=FALSE;gBS->RestoreTPL(Old);}
  return Restored?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
RETURN_STATUS EFIAPI SerialPortSetAttributes(UINT64 *Baud,UINT32 *Depth,UINT32 *Timeout,
  EFI_PARITY_TYPE *Parity,UINT8 *Bits,EFI_STOP_BITS_TYPE *Stop) {
  if (!Baud || !Depth || !Timeout || !Parity || !Bits || !Stop) return RETURN_INVALID_PARAMETER;
  *Baud=115200; *Depth=sizeof(mRx); *Timeout=0; *Parity=NoParity; *Bits=8; *Stop=OneStopBit;
  return RETURN_SUCCESS;
}




