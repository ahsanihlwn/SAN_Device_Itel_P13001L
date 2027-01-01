/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include "UsbBoardBulkTransfer.h"
P13_BOARD_BULK_RESULT P13BoardBulkTransfer(P13_BOARD_BULK_PIPE *s,CONST P13_BOARD_BULK_REQUEST *q,
 const P13_BULK_RUNNER_IO *run,UINT8 *buf,UINTN *len,UINT8 *toggle,P13_BULK_STATE *detail){
 P13_BULK_TRANSFER transfer;P13_BULK_STATE state;P13_TARGET_RESULT target;UINT64 now;UINTN requested;
 if(!s||!q||!run||!run->now_ms||!run->service||!run->wait||!buf||!len||!*len||
    !toggle||*toggle>1||!detail||!q->TimeoutMs||!q->MaxSteps)return P13_BOARD_BULK_INVALID;
 if(!P13BoardBulkPipeHealthy(s)||run->service(run->context)!=1||!P13BoardBulkPipeHealthy(s))return P13_BOARD_BULK_IO_FAILED;
 now=run->now_ms(run->context);if(q->TimeoutMs>~(UINT64)0-now)return P13_BOARD_BULK_INVALID;
 target=P13BoardBulkPipeTarget(s,q->Speed,q->DeviceEp,q->Address,q->MaxPacket,q->RootHigh,q->Parent,q->Translator,q->Port,q->MultiTt);
 if(target==P13_TARGET_REJECT)return P13_BOARD_BULK_TARGET_REJECT;
 if(target!=P13_TARGET_APPLIED)return P13_BOARD_BULK_UNCERTAIN;
 if(run->service(run->context)!=1||!P13BoardBulkPipeHealthy(s))return P13_BOARD_BULK_IO_FAILED;
 requested=*len;ZeroMem(&transfer,sizeof(transfer));*detail=P13_BULK_NEW;
 if(!P13BulkBegin(&transfer,&s->Io,s->Board.Input?1:0,q->MaxPacket,buf,requested,*toggle,now,q->TimeoutMs))return P13_BOARD_BULK_INVALID;
 state=P13BulkRun(&transfer,run,q->MaxSteps);*len=transfer.actual;*toggle=(UINT8)transfer.toggle;*detail=state;
 if(state!=P13_BULK_DONE||!P13BoardBulkPipeHealthy(s))return P13_BOARD_BULK_IO_FAILED;
 return P13_BOARD_BULK_OK;
}
