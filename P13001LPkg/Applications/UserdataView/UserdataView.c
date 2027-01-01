/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Read-only BlockIO window into userdata. Requires the existing read-only UFS
 * parent and both copies of the exact, verified live GPT. No hardware access.
 */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include "UserdataWindow.h"
STATIC EFI_BLOCK_IO_PROTOCOL *mParent,mBlock;
STATIC EFI_BLOCK_IO_MEDIA mMedia;
STATIC EFI_HANDLE mHandle;
STATIC EFI_GUID mParentGuid={0xf7bbd8cb,0x2dfa,0x4092,{0x90,0xe8,0x11,0x27,0x00,0x00,0x00,0x02}};
STATIC EFI_GUID mViewGuid={0x347845e1,0xa54d,0x4d1e,{0x91,0xab,0x50,0x31,0x33,0x55,0x44,0x56}};
#pragma pack(1)
STATIC struct {VENDOR_DEVICE_PATH Vendor;UINT64 First,Blocks;EFI_DEVICE_PATH_PROTOCOL End;} mPath;
#pragma pack()
STATIC BOOLEAN ParentPath(EFI_DEVICE_PATH_PROTOCOL *Path) {
  VENDOR_DEVICE_PATH *V=(VOID *)Path;UFS_DEVICE_PATH *U;UINT64 Base;
  if(!Path || Path->Type!=HARDWARE_DEVICE_PATH || Path->SubType!=HW_VENDOR_DP ||
     Path->Length[0]!=sizeof(*V)+8 || Path->Length[1] || !CompareGuid(&V->Guid,&mParentGuid)) return FALSE;
  CopyMem(&Base,(UINT8 *)V+sizeof(*V),8);if(Base!=0x11270000) return FALSE;
  U=(VOID *)((UINT8 *)Path+sizeof(*V)+8);
  if(U->Header.Type!=MESSAGING_DEVICE_PATH || U->Header.SubType!=MSG_UFS_DP ||
     U->Header.Length[0]!=sizeof(*U) || U->Header.Length[1] || U->Pun || U->Lun!=2) return FALSE;
  Path=(VOID *)(U+1);
  return Path->Type==END_DEVICE_PATH_TYPE && Path->SubType==END_ENTIRE_DEVICE_PATH_SUBTYPE &&
         Path->Length[0]==sizeof(*Path) && !Path->Length[1];
}
STATIC EFI_STATUS EFIAPI Reset(EFI_BLOCK_IO_PROTOCOL *This,BOOLEAN Extended) {
  (VOID)Extended;return This==&mBlock && mParent->Media->MediaPresent?EFI_SUCCESS:EFI_NO_MEDIA;
}
STATIC EFI_STATUS EFIAPI Read(EFI_BLOCK_IO_PROTOCOL *This,UINT32 Id,EFI_LBA Lba,UINTN Bytes,VOID *Buffer) {
  MTK_U64 Physical;
  if(This!=&mBlock) return EFI_INVALID_PARAMETER;
  if(Id!=mMedia.MediaId || mParent->Media->MediaId!=Id) return EFI_MEDIA_CHANGED;
  if(!mParent->Media->MediaPresent) return EFI_NO_MEDIA;
  if(!Bytes) return EFI_SUCCESS;
  if(!Buffer) return EFI_INVALID_PARAMETER;
  if(Bytes%4096) return EFI_BAD_BUFFER_SIZE;
  if(!P13UserdataTranslate(Lba,Bytes/4096,&Physical)) return EFI_INVALID_PARAMETER;
  return mParent->ReadBlocks(mParent,Id,Physical,Bytes,Buffer);
}
STATIC EFI_STATUS EFIAPI Write(EFI_BLOCK_IO_PROTOCOL *This,UINT32 Id,EFI_LBA Lba,UINTN Bytes,VOID *Buffer) {
  (VOID)This;(VOID)Id;(VOID)Lba;(VOID)Bytes;(VOID)Buffer;return EFI_WRITE_PROTECTED;
}
STATIC EFI_STATUS EFIAPI Flush(EFI_BLOCK_IO_PROTOCOL *This) {return This==&mBlock?EFI_SUCCESS:EFI_INVALID_PARAMETER;}
EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_HANDLE *Handles;UINTN Count,I,Found=0;EFI_DEVICE_PATH_PROTOCOL *Path;
  EFI_BLOCK_IO_PROTOCOL *Parent;EFI_STATUS S,Connected;MTK_U64 A,B;
  STATIC UINT8 Head[4096],Tail[4096],PA[8192],BA[8192];
  (VOID)Image;(VOID)Table;
  S=gBS->LocateHandleBuffer(ByProtocol,&gEfiBlockIoProtocolGuid,NULL,&Count,&Handles);
  if(EFI_ERROR(S)) return S;
  for(I=0;I<Count;++I) {
    if(EFI_ERROR(gBS->HandleProtocol(Handles[I],&gEfiDevicePathProtocolGuid,(VOID **)&Path))) continue;
    if(Path->Type==HARDWARE_DEVICE_PATH && Path->SubType==HW_VENDOR_DP &&
       Path->Length[0]>=sizeof(VENDOR_DEVICE_PATH) && !Path->Length[1] &&
       CompareGuid(&((VENDOR_DEVICE_PATH *)Path)->Guid,&mViewGuid)) {gBS->FreePool(Handles);return EFI_ALREADY_STARTED;}
    if(!ParentPath(Path) || EFI_ERROR(gBS->HandleProtocol(Handles[I],&gEfiBlockIoProtocolGuid,(VOID **)&Parent))) continue;
    if(!Parent->Media || Parent->Media->LogicalPartition || !Parent->Media->ReadOnly ||
       !Parent->Media->MediaPresent || Parent->Media->BlockSize!=4096 ||
       Parent->Media->LastBlock!=P13_PHYSICAL_BLOCKS-1 || Parent->Media->IoAlign>1) continue;
    mParent=Parent;++Found;
  }
  gBS->FreePool(Handles);if(Found!=1) return EFI_NOT_FOUND;
  S=mParent->ReadBlocks(mParent,mParent->Media->MediaId,1,sizeof(Head),Head);if(EFI_ERROR(S)) return S;
  S=mParent->ReadBlocks(mParent,mParent->Media->MediaId,P13_PHYSICAL_BLOCKS-1,sizeof(Tail),Tail);if(EFI_ERROR(S)) return S;
  if(!P13UserdataHeader(Head,1,&A) || !P13UserdataHeader(Tail,P13_PHYSICAL_BLOCKS-1,&B)) return EFI_COMPROMISED_DATA;
  S=mParent->ReadBlocks(mParent,mParent->Media->MediaId,A,sizeof(PA),PA);if(EFI_ERROR(S)) return S;
  S=mParent->ReadBlocks(mParent,mParent->Media->MediaId,B,sizeof(BA),BA);if(EFI_ERROR(S)) return S;
  if(!P13UserdataTables(Head,Tail,PA,BA)) return EFI_COMPROMISED_DATA;
  CopyMem(&mMedia,mParent->Media,sizeof(mMedia));mMedia.LastBlock=P13_USERDATA_BLOCKS-1;
  mMedia.LogicalPartition=FALSE;mMedia.ReadOnly=TRUE;
  mBlock.Revision=EFI_BLOCK_IO_PROTOCOL_REVISION3;mBlock.Media=&mMedia;
  mBlock.Reset=Reset;mBlock.ReadBlocks=Read;mBlock.WriteBlocks=Write;mBlock.FlushBlocks=Flush;
  ZeroMem(&mPath,sizeof(mPath));mPath.Vendor.Header.Type=HARDWARE_DEVICE_PATH;mPath.Vendor.Header.SubType=HW_VENDOR_DP;
  mPath.Vendor.Header.Length[0]=sizeof(mPath.Vendor)+16;CopyMem(&mPath.Vendor.Guid,&mViewGuid,sizeof(mViewGuid));
  mPath.First=P13_USERDATA_FIRST;mPath.Blocks=P13_USERDATA_BLOCKS;
  mPath.End.Type=END_DEVICE_PATH_TYPE;mPath.End.SubType=END_ENTIRE_DEVICE_PATH_SUBTYPE;mPath.End.Length[0]=sizeof(mPath.End);
  S=gBS->InstallMultipleProtocolInterfaces(&mHandle,&gEfiDevicePathProtocolGuid,&mPath,&gEfiBlockIoProtocolGuid,&mBlock,NULL);
  if(EFI_ERROR(S)) return S;
  Connected=gBS->ConnectController(mHandle,NULL,NULL,TRUE);
  Print(L"P13001L userdata window: %lu blocks of 4096 bytes, READ ONLY; connect %r.\r\n",P13_USERDATA_BLOCKS,Connected);
  return EFI_SUCCESS; // Resident driver callbacks must remain loaded.
}
