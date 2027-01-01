/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include "UsbBoardBulkPipe.h"
static int guard(void*v){P13_BOARD_BULK_PIPE*s=v;
 if(!s||s->Fault||!P13BoardBulkRegsHealthy(&s->Board)){if(s)s->Fault=TRUE;return 0;}return 1;
}
static void barrier(void*v){(void)v;MemoryFence();}
static int event(void*v,uint8_t ep){P13_BOARD_BULK_PIPE*s=v;
 if(!guard(s))return -1;return P13EndpointEventTake(&s->Event,ep);
}
EFI_STATUS P13BoardBulkPipeOpen(P13_BOARD_BULK_PIPE*s,P13_BOARD_HOST_PIO*host,VOID*ctx,
 int (*lease)(VOID*,UINT8,int),UINT8 ep,BOOLEAN input){EFI_STATUS status;int ok;
 if(!s||!host||!lease||s->Open||s->Fault||input>1)return EFI_INVALID_PARAMETER;
 status=P13BoardBulkRegsOpen(&s->Board,host,ctx,lease,ep,input);if(EFI_ERROR(status))return status;
 ok=P13EndpointEventInit(&s->Event,&s->Board.Registers,s,guard,barrier,ep,input?1:0);
 if(ok){if(input)ok=P13BulkRxPioInit(&s->Rx,&s->Board.Registers,&s->Board.Toggle,s,guard,event,ep,&s->Raw);
  else ok=P13BulkTxPioInit(&s->Tx,&s->Board.Registers,&s->Board.Toggle,s,guard,event,ep,&s->Raw);}
 if(ok)ok=P13BulkEventBridgeInit(&s->Bridge,&s->Event,&s->Raw,&s->Io);
 if(!ok||!guard(s)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 s->Open=TRUE;return EFI_SUCCESS;
}
int P13BoardBulkPipeHealthy(VOID*v){P13_BOARD_BULK_PIPE*s=v;
 if(!s||!s->Open||s->Fault||s->Board.Fault||s->Event.fault||s->Bridge.fault||s->Tx.fault||s->Rx.fault||!guard(s)){if(s)s->Fault=TRUE;return 0;}return 1;
}
