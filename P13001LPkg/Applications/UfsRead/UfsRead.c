/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "UfsTransport.h"
#include "UfsBootQuiet.h"
STATIC BOOLEAN mQuiet;
STATIC UINT32 Le32(CONST UINT8 *P) {return P[0]|((UINT32)P[1]<<8)|((UINT32)P[2]<<16)|((UINT32)P[3]<<24);}
STATIC UINT64 Le64(CONST UINT8 *P) {return Le32(P)|((UINT64)Le32(P+4)<<32);}
STATIC EFI_STATUS Gpt(VOID) {
  UINT8 Header[512];UINT32 HeaderSize,Expected,Crc,Count,EntrySize,ArrayCrc,ArrayBytes,I;
  UINT64 ArrayLba;EFI_STATUS S;CHAR16 Name[37];UINT8 *Entry;UINTN J;
  S=Blocks(1,1);if (EFI_ERROR(S)) return S;
  if (CompareMem(mData,"EFI PART",8)!=0) return EFI_NOT_FOUND;
  HeaderSize=Le32(mData+12);Expected=Le32(mData+16);
  if (HeaderSize<92 || HeaderSize>sizeof(Header)) return EFI_COMPROMISED_DATA;
  CopyMem(Header,mData,HeaderSize);ZeroMem(Header+16,4);
  S=gBS->CalculateCrc32(Header,HeaderSize,&Crc);if (EFI_ERROR(S) || Crc!=Expected) return EFI_CRC_ERROR;
  ArrayLba=Le64(mData+72);Count=Le32(mData+80);EntrySize=Le32(mData+84);ArrayCrc=Le32(mData+88);
  if (ArrayLba>MAX_UINT32 || !Count || Count>128 || EntrySize!=128) return EFI_UNSUPPORTED;
  ArrayBytes=Count*EntrySize;
  Print(L"GPT header CRC PASS; entries LBA %lu count %u size %u\r\n",ArrayLba,Count,EntrySize);
  S=Blocks((UINT32)ArrayLba,(UINT16)((ArrayBytes+mBlockSize-1)/mBlockSize));if (EFI_ERROR(S)) return S;
  S=gBS->CalculateCrc32(mData,ArrayBytes,&Crc);if (EFI_ERROR(S) || Crc!=ArrayCrc) return EFI_CRC_ERROR;
  Print(L"GPT entry-array CRC PASS; partition inventory follows (no media writes):\r\n");
  for (I=0;I<Count;++I) {
    Entry=mData+I*EntrySize;
    for (J=0;J<16 && Entry[J]==0;++J) {}
    if (J==16) continue;
    CopyMem(Name,Entry+56,72);Name[36]=0;
    if (!mQuiet) Print(L"%u %s LBA %lu..%lu\r\n",I+1,Name,Le64(Entry+32),Le64(Entry+40));
  }
  return EFI_SUCCESS;
}
EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_STATUS S;UINT8 Cdb[16]={0};UINTN Retry;
  (VOID)Table;mQuiet=P13001LUfsQuietRequested(Image);
  S=Board();if (EFI_ERROR(S)) return S;
  Print(L"P13001L read-only UFS LUN2 bootstrap; no media-write commands available.\r\n");
  if (!MtkGuardArm(&mGuard,31,GuardRead,GuardWrite,NULL)) return EFI_DEVICE_ERROR;
  S=Open();if (EFI_ERROR(S)) goto Done;
  for (Retry=0;Retry<3;++Retry) {
    S=Command(Cdb,0);if (!EFI_ERROR(S) || mScsiStatus!=2 || mSenseKey!=6) break;
  }
  if (EFI_ERROR(S)) goto Done;
  Cdb[0]=0x25;S=Command(Cdb,8);if (EFI_ERROR(S)) goto Done;
  mLastLba=Be32(mData);mBlockSize=Be32(mData+4);
  if (mLastLba==MAX_UINT32 || mBlockSize<512 || mBlockSize>4096 || (mBlockSize&(mBlockSize-1))) {S=EFI_UNSUPPORTED;goto Done;}
  Print(L"LUN2 last LBA %u block bytes %u capacity %lu bytes\r\n",mLastLba,mBlockSize,((UINT64)mLastLba+1)*mBlockSize);
  S=Gpt();
Done:
  if (!Close()) {
    Print(L"DMA not idle; buffers retained. Waiting for bounded watchdog recovery.\r\n");
    for (;;) __asm__ volatile("wfe");
  }
  if (!MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL)) return EFI_DEVICE_ERROR;
  Print(L"UFS read-only result %r; inherited request list restored; watchdog disarmed.\r\n",S);
  return S;
}
