/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardDmaFlush.h"
static int valid(P13_BOARD_DMA_FLUSH*s){
 if(!s||!s->Open||s->Fault||!s->ExclusiveAndQuiescent||!s->QmuStopped||
    s->ExclusiveAndQuiescent(s->Context)!=1||s->QmuStopped(s->Context)!=1){if(s)s->Fault=TRUE;return 0;}return 1;
}
EFI_STATUS P13BoardDmaFlushOpen(P13_BOARD_DMA_FLUSH*s,CONST VOID*Fdt,UINT32 FdtSize,
 VOID*Context,int (*Guard)(VOID *),int (*QmuStopped)(VOID *)){
 EFI_STATUS Status;
 if(!s||!Fdt||!FdtSize||!Guard||!QmuStopped||s->Open||s->Flushed||s->Fault)return EFI_INVALID_PARAMETER;
 Status=UsbReadBoard(Fdt,FdtSize,&s->Board);if(EFI_ERROR(Status))return Status;
 s->Context=Context;s->ExclusiveAndQuiescent=Guard;s->QmuStopped=QmuStopped;s->Open=TRUE;
 if(!valid(s))return EFI_NOT_READY;return EFI_SUCCESS;
}
int P13BoardDmaFlushRun(VOID*Context){P13_BOARD_DMA_FLUSH*s=Context;UINTN channel,base;
 if(!s||s->Flushed||!valid(s))return -1;
 /* Shipped musb_flush_dma_transcation clears control/address/count with
  * 32-bit writes. dma_channel_abort and dma_channel_program access the
  * channel control as 16-bit; USB_DMA_status tests enable bit 0. The native
  * controller reads nonzero in the upper half even with 16-bit controls zero.
  * Verify the 16-bit control, without claiming the upper bits are cleared. */
 for(channel=0;channel<8;channel++){
  base=s->Board.Controller+0x204U+channel*0x10U;
  if(!valid(s))return -1;MmioWrite32(base,0);
  if(!valid(s))return -1;MmioWrite32(base+4,0);
  if(!valid(s))return -1;MmioWrite32(base+8,0);
  if(!valid(s)||MmioRead16(base)!=0||!valid(s)){s->Fault=TRUE;return -1;}
 }
 s->Flushed=TRUE;return 0;
}
