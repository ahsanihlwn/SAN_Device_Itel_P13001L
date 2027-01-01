#ifndef P13_UFS_TRANSPORT_H
#define P13_UFS_TRANSPORT_H
/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Polling read-only UFS bootstrap, reusing LK's active link. The only SCSI
 * opcodes the DMA builder accepts are TUR/INQUIRY/READ CAPACITY10/READ10 on LUN2.
 * No UIC, PHY, query, RPMB, boot-LUN or media-writing commands are issued.
 */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DmaLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "RecoveryGuard.h"
#include "ReadWire.h"
#include "../Fastboot/BootloaderConfig.h"
extern EFI_GUID gP13001LBootInfoHobGuid;
#define HC 0x11270000U
#define DMA_PAGES 18U
#define DATA_BYTES 65536U
STATIC UINT8 *mDma,*mCommand,*mData,mTag,mScsiStatus,mSenseKey;
STATIC EFI_PHYSICAL_ADDRESS mBus;
STATIC VOID *mMapping;
STATIC UINT32 mOldBase,mOldBaseHigh,mOldRun,mOldIe,mBlockSize,mLastLba;
STATIC BOOLEAN mSwapped;
STATIC MTK_GUARD_STATE mGuard;
STATIC UINT32 R(UINT32 O) {return MmioRead32(HC+O);}
STATIC VOID W(UINT32 O,UINT32 V) {MmioWrite32(HC+O,V);__asm__ volatile("dsb sy" ::: "memory");}
STATIC MTK_U32 GuardRead(MTK_U64 A,VOID *C) {(VOID)C;return MmioRead32((UINTN)A);}
STATIC VOID GuardWrite(MTK_U64 A,MTK_U32 V,VOID *C) {(VOID)C;MmioWrite32((UINTN)A,V);__asm__ volatile("dsb sy" ::: "memory");}
STATIC UINT32 Be32(CONST UINT8 *P) {return ((UINT32)P[0]<<24)|((UINT32)P[1]<<16)|((UINT32)P[2]<<8)|P[3];}
STATIC BOOLEAN Wait(UINT32 O,UINT32 Mask,UINT32 Value,UINTN Polls) {
  while (Polls--) {if ((R(O)&Mask)==Value) return TRUE;gBS->Stall(100);}
  return FALSE;
}
STATIC EFI_STATUS Board(VOID) {
  VOID *Hob=GetFirstGuidHob(&gP13001LBootInfoHobGuid);CONST MTK_BOOT_INFO *I;
  CONST VOID *F;INT32 N,L;CONST fdt32_t *P;CONST CHAR8 *State;P13001L_BOOTLOADER_CONFIG C;EFI_STATUS S;
  if (Hob==NULL || GET_GUID_HOB_DATA_SIZE(Hob)!=sizeof(*I)) return EFI_NOT_FOUND;
  I=GET_GUID_HOB_DATA(Hob);
  if (I->Magic!=MTK_BOOT_INFO_MAGIC || I->Version!=MTK_BOOT_INFO_VERSION || I->Size!=sizeof(*I)) return EFI_COMPROMISED_DATA;
  F=(CONST VOID *)(UINTN)I->FdtAddress;S=ReadBootloaderConfig(F,I->FdtSize,&C);if (EFI_ERROR(S)) return S;
  if (fdt_node_check_compatible(F,0,"mediatek,MT6789")) return EFI_UNSUPPORTED;
  N=fdt_path_offset(F,"/soc/ufshci@11270000");
  if (N<0 || fdt_node_check_compatible(F,N,"mediatek,mt8183-ufshci")) return EFI_UNSUPPORTED;
  State=fdt_getprop(F,N,"status",&L);
  if (State && !fdt_stringlist_contains(State,L,"okay") && !fdt_stringlist_contains(State,L,"ok")) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,N,"reg",&L);
  if (P==NULL || L!=16 || fdt32_to_cpu(P[0]) || fdt32_to_cpu(P[1])!=HC ||
      fdt32_to_cpu(P[2]) || fdt32_to_cpu(P[3])!=0x2300) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}
STATIC EFI_STATUS Open(VOID) {
  EFI_STATUS S;UINTN Bytes=DMA_PAGES*EFI_PAGE_SIZE;
  if (R(8)!=0x200 || !(R(0x34)&1) || (R(0x30)&15)!=15 || R(0x58) || R(0x78)) return EFI_NOT_READY;
  S=DmaAllocateBuffer(EfiBootServicesData,DMA_PAGES,(VOID **)&mDma);if (EFI_ERROR(S)) return S;
  S=DmaMap(MapOperationBusMasterCommonBuffer,mDma,&Bytes,&mBus,&mMapping);
  if (EFI_ERROR(S)) return S;
  if (Bytes!=DMA_PAGES*EFI_PAGE_SIZE || (mBus&4095) || mBus>0xffffffffULL-Bytes) return EFI_UNSUPPORTED;
  mCommand=mDma+4096;mData=mDma+8192;
  ZeroMem(mDma,DMA_PAGES*EFI_PAGE_SIZE);
  mOldBase=R(0x50);mOldBaseHigh=R(0x54);mOldRun=R(0x60);mOldIe=R(0x24);
  // All LK requests were proved idle before changing the request-list base.
  W(0x24,0);W(0x60,0);
  if (!Wait(0x60,1,0,1000)) {W(0x24,mOldIe);W(0x60,mOldRun);return EFI_TIMEOUT;}
  W(0x50,(UINT32)mBus);W(0x54,(UINT32)(mBus>>32));mSwapped=TRUE;
  W(0x60,1);return EFI_SUCCESS;
}
STATIC EFI_STATUS Command(CONST UINT8 Cdb[16],UINT32 Bytes) {
  UINT8 *Response=mCommand+P13_UFS_RESPONSE_OFFSET;UINT8 Tag=mTag++;INTN Valid;
  if (R(0x58)!=0 || !P13UfsReadCommand(mDma,mCommand,Cdb,Tag,mBus+4096,mBus+8192,Bytes)) return EFI_INVALID_PARAMETER;
  ZeroMem(mData,DATA_BYTES);MemoryFence();W(0x58,1);
  if (!Wait(0x58,1,0,20000)) return EFI_TIMEOUT;
  MemoryFence();W(0x20,1); // Acknowledge only our transfer-completion status.
  mScsiStatus=Response[7];Valid=P13UfsReadResponse(mDma,Response,Tag,&mSenseKey);
#if !defined(P13_UFS_TRANSPORT_QUIET)
  Print(L"READONLY CDB %02x LUN2 bytes %u OCS %02x UPIU %02x tag %02x SCSI %02x sense %x\r\n",
    Cdb[0],Bytes,mDma[8],Response[0],Response[3],mScsiStatus,mSenseKey);
#endif
#if defined(P13_UFS_RESPONSE_DIAGNOSTICS)
  /* Only this request's owned UPIU response, never media contents or RAM scans. */
  {
    UINTN Index;
    Print(L"UPIU response64 decoder %d:",Valid);
    for (Index=0;Index<64;++Index) Print(L" %02x",Response[Index]);
    Print(L"\r\n");
  }
#endif
  if (Valid!=1) return EFI_DEVICE_ERROR;
  return EFI_SUCCESS;
}
STATIC EFI_STATUS Blocks(UINT32 Lba,UINT16 Count) {
  UINT8 Cdb[16]={0};UINT32 Bytes=(UINT32)Count*mBlockSize;
  if (!Count || Bytes>DATA_BYTES || Lba>mLastLba || (UINT32)Count-1>mLastLba-Lba) return EFI_INVALID_PARAMETER;
  Cdb[0]=0x28;Cdb[2]=(UINT8)(Lba>>24);Cdb[3]=(UINT8)(Lba>>16);Cdb[4]=(UINT8)(Lba>>8);Cdb[5]=(UINT8)Lba;
  Cdb[7]=(UINT8)(Count>>8);Cdb[8]=(UINT8)Count;return Command(Cdb,Bytes);
}
STATIC BOOLEAN Close(VOID) {
  if (mSwapped) {
    // Never free DMA buffers that the controller could still be accessing.
    if (!Wait(0x58,MAX_UINT32,0,20000)) return FALSE;
    W(0x60,0);if (!Wait(0x60,1,0,1000)) return FALSE;
    W(0x50,mOldBase);W(0x54,mOldBaseHigh);W(0x60,mOldRun);W(0x24,mOldIe);mSwapped=FALSE;
  }
  if (mMapping) {DmaUnmap(mMapping);mMapping=NULL;}
  if (mDma) {DmaFreeBuffer(DMA_PAGES,mDma);mDma=NULL;}
  return TRUE;
}
#endif
