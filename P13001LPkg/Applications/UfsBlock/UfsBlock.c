/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Resident polling BlockIO for UFS user LUN2. Only read CDBs are available.
 * Run the separately validated UFSWAKE probe before loading this driver.
 */
#define P13_UFS_TRANSPORT_QUIET
#include "../UfsRead/UfsTransport.h"
#include "newHandoff.h"
#include <Library/TimerLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
STATIC EFI_BLOCK_IO_MEDIA mMedia;
STATIC EFI_BLOCK_IO_PROTOCOL mBlock;
STATIC EFI_HANDLE mHandle;
STATIC EFI_EVENT mExit;
STATIC BOOLEAN mBusy,mReady;
#pragma pack(1)
STATIC struct {
  VENDOR_DEVICE_PATH Controller;
  UINT64 Base;
  UFS_DEVICE_PATH Ufs;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath;
#pragma pack()
STATIC EFI_GUID mControllerGuid={0xf7bbd8cb,0x2dfa,0x4092,{0x90,0xe8,0x11,0x27,0x00,0x00,0x00,0x02}};

STATIC EFI_STATUS EFIAPI Reset(EFI_BLOCK_IO_PROTOCOL *This,BOOLEAN Extended) {
  UINT8 Cdb[16]={0};EFI_STATUS S;
  (VOID)Extended;
  if (This!=&mBlock) return EFI_INVALID_PARAMETER;
  if (!mReady || mBusy) return EFI_NOT_READY;
  mBusy=TRUE;S=Command(Cdb,0);mBusy=FALSE;return S;
}
STATIC EFI_STATUS EFIAPI Read(EFI_BLOCK_IO_PROTOCOL *This,UINT32 MediaId,EFI_LBA Lba,UINTN Bytes,VOID *Buffer) {
  UINTN Count,Part;UINT8 *Out=Buffer;EFI_STATUS S=EFI_SUCCESS;
  if (This!=&mBlock) return EFI_INVALID_PARAMETER;
  if (MediaId!=mMedia.MediaId) return EFI_MEDIA_CHANGED;
  if (!mReady || !mMedia.MediaPresent) return EFI_NO_MEDIA;
  if (Bytes==0) return EFI_SUCCESS;
  if (Buffer==NULL) return EFI_INVALID_PARAMETER;
  if (Bytes%mBlockSize) return EFI_BAD_BUFFER_SIZE;
  Count=Bytes/mBlockSize;
  if (Lba>mLastLba || Count-1>(UINTN)(mLastLba-Lba)) return EFI_INVALID_PARAMETER;
  if (mBusy) return EFI_NOT_READY;
  mBusy=TRUE;
  while (Count) {
    Part=MIN(Count,DATA_BYTES/mBlockSize);
    S=Blocks((UINT32)Lba,(UINT16)Part);if (EFI_ERROR(S)) break;
    CopyMem(Out,mData,Part*mBlockSize);Out+=Part*mBlockSize;Lba+=Part;Count-=Part;
  }
  if (EFI_ERROR(S)) {
    mReady=FALSE;mMedia.MediaPresent=FALSE;
    // The controller must stop before any loader can reclaim backing pages.
    W(0x24,0);W(0x60,0);W(0x34,0);
    Print(L"UFS read transport failed %r; controller disabled, reboot required.\r\n",S);
  }
  mBusy=FALSE;return S;
}
STATIC EFI_STATUS EFIAPI Write(EFI_BLOCK_IO_PROTOCOL *This,UINT32 Id,EFI_LBA Lba,UINTN Bytes,VOID *Buffer) {
  (VOID)This;(VOID)Id;(VOID)Lba;(VOID)Bytes;(VOID)Buffer;
  return EFI_WRITE_PROTECTED;
}
STATIC EFI_STATUS EFIAPI Flush(EFI_BLOCK_IO_PROTOCOL *This) {
  return This==&mBlock ? EFI_SUCCESS : EFI_INVALID_PARAMETER;
}
STATIC MTK_U32 HandoffRead(VOID *Context,MTK_U32 Offset) {
  (VOID)Context;return R(Offset);
}
STATIC VOID HandoffWrite(VOID *Context,MTK_U32 Offset,MTK_U32 Value) {
  (VOID)Context;W(Offset,Value);
}
STATIC VOID HandoffDelay(VOID *Context,MTK_U32 Us) {
  (VOID)Context;
  // The platform's ArmArchTimerLib polls CNTPCT directly; no gBS->Stall.
  MicroSecondDelay(Us);
}
STATIC int HandoffArm(VOID *Context) {
  (VOID)Context;return MtkGuardArm(&mGuard,5,GuardRead,GuardWrite,NULL);
}
STATIC int HandoffDisarm(VOID *Context) {
  (VOID)Context;return MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL);
}
STATIC VOID HandoffFailStop(VOID *Context) {
  (VOID)Context;
  // EBS cannot return an error. Keep its caller here, retaining every DMA
  // allocation. An armed reset-only watchdog can reboot the platform; guard
  // failure still requires permanent stop even if reset cannot be guaranteed.
  for (;;) __asm__ volatile("wfe");
}
STATIC VOID EFIAPI ExitBoot(EFI_EVENT Event,VOID *Context) {
  P13_UFS_HANDOFF_IO Io={NULL,HandoffRead,HandoffWrite,HandoffDelay,
                        HandoffArm,HandoffDisarm,HandoffFailStop};
  (VOID)Event;(VOID)Context;
  mReady=FALSE;mMedia.MediaPresent=FALSE;
  // No transport Wait/Close, Boot Services, unmap or free at EBS. Preserve the
  // initialized HCE/link required by the Windows native UFS bootstrap.
  if (!P13UfsEfiHandoff(&Io,mBusy)) HandoffFailStop(NULL);
}
EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_STATUS S,Connected;UINT8 Cdb[16]={0};UINTN Retry;
  (VOID)Image;(VOID)Table;
  S=Board();if (EFI_ERROR(S)) return S;
  if (!MtkGuardArm(&mGuard,31,GuardRead,GuardWrite,NULL)) return EFI_DEVICE_ERROR;
  S=Open();if (EFI_ERROR(S)) goto Fail;
  for (Retry=0;Retry<3;++Retry) {
    S=Command(Cdb,0);if (!EFI_ERROR(S) || mScsiStatus!=2 || mSenseKey!=6) break;
  }
  if (EFI_ERROR(S)) goto Fail;
  Cdb[0]=0x25;S=Command(Cdb,8);if (EFI_ERROR(S)) goto Fail;
  mLastLba=Be32(mData);mBlockSize=Be32(mData+4);
  if (mLastLba!=62507007 || mBlockSize!=4096) {S=EFI_UNSUPPORTED;goto Fail;}
  ZeroMem(&mMedia,sizeof(mMedia));mMedia.MediaId=1;mMedia.MediaPresent=TRUE;
  mMedia.ReadOnly=TRUE;mMedia.BlockSize=mBlockSize;mMedia.LastBlock=mLastLba;
  mMedia.IoAlign=1;mMedia.LogicalBlocksPerPhysicalBlock=1;mMedia.OptimalTransferLengthGranularity=16;
  mBlock.Revision=EFI_BLOCK_IO_PROTOCOL_REVISION3;mBlock.Media=&mMedia;
  mBlock.Reset=Reset;mBlock.ReadBlocks=Read;mBlock.WriteBlocks=Write;mBlock.FlushBlocks=Flush;
  ZeroMem(&mPath,sizeof(mPath));mPath.Controller.Header.Type=HARDWARE_DEVICE_PATH;
  mPath.Controller.Header.SubType=HW_VENDOR_DP;
  mPath.Controller.Header.Length[0]=sizeof(mPath.Controller)+sizeof(mPath.Base);
  CopyMem(&mPath.Controller.Guid,&mControllerGuid,sizeof(mControllerGuid));mPath.Base=HC;
  mPath.Ufs.Header.Type=MESSAGING_DEVICE_PATH;mPath.Ufs.Header.SubType=MSG_UFS_DP;
  mPath.Ufs.Header.Length[0]=sizeof(mPath.Ufs);mPath.Ufs.Pun=0;mPath.Ufs.Lun=2;
  mPath.End.Type=END_DEVICE_PATH_TYPE;mPath.End.SubType=END_ENTIRE_DEVICE_PATH_SUBTYPE;
  mPath.End.Length[0]=sizeof(mPath.End);
  S=gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,ExitBoot,NULL,&gEfiEventExitBootServicesGuid,&mExit);
  if (EFI_ERROR(S)) goto Fail;
  mReady=TRUE;
  S=gBS->InstallMultipleProtocolInterfaces(&mHandle,&gEfiDevicePathProtocolGuid,&mPath,
                                          &gEfiBlockIoProtocolGuid,&mBlock,NULL);
  if (EFI_ERROR(S)) {mReady=FALSE;gBS->CloseEvent(mExit);goto Fail;}
  Connected=gBS->ConnectController(mHandle,NULL,NULL,TRUE);
  if (!MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL)) {
    // Protocol callbacks already point into this image: never return an error
    // that would let the image loader discard its resident code.
    Print(L"Watchdog disarm failed after publication; waiting for recovery reset.\r\n");
    for (;;) __asm__ volatile("wfe");
  }
  Print(L"P13001L UFS BlockIO resident: LUN2, 4096-byte sectors, %lu bytes, READ ONLY.\r\n",
    ((UINT64)mLastLba+1)*mBlockSize);
  Print(L"Partition connection %r; media writes always return Write Protected.\r\n",Connected);
  return EFI_SUCCESS;
Fail:
  if (!Close()) {for (;;) __asm__ volatile("wfe");}
  MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL);
  Print(L"UFS BlockIO not installed: %r. Run UFSWAKE after a fresh LK boot.\r\n",S);
  return S;
}
