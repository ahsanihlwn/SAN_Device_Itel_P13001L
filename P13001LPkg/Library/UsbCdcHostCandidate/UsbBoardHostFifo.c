/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardHostFifo.h"
#include "../MusbHostControlLib/MusbFifoApply.h"
enum {INDEX=0x0e,TXSIZE=0x62,RXSIZE=0x63,TXADDR=0x64,RXADDR=0x66};
static int healthy(P13_BOARD_HOST_FIFO*s){
 if(!s||s->Fault||!s->Host||!s->QuiescentAndCapacityVerified||
    P13BoardHostPioHealthy(s->Host)!=1||s->QuiescentAndCapacityVerified(s->Context,s->Capacity)!=1){if(s)s->Fault=TRUE;return 0;}
 return 1;
}
static int r8(void*v,uint16_t r,uint8_t*x){P13_BOARD_HOST_FIFO*s=v;
 if(!x||(r!=INDEX&&r!=TXSIZE&&r!=RXSIZE)||!healthy(s))return -1;
 *x=MmioRead8(s->Host->Board.Controller+r);return healthy(s)?0:-1;
}
static int r16(void*v,uint16_t r,uint16_t*x){P13_BOARD_HOST_FIFO*s=v;
 if(!x||(r!=TXADDR&&r!=RXADDR)||!healthy(s))return -1;
 *x=MmioRead16(s->Host->Board.Controller+r);return healthy(s)?0:-1;
}
static int w8(void*v,uint16_t r,uint8_t x){P13_BOARD_HOST_FIFO*s=v;
 if(!healthy(s)||((r==INDEX)?x>15:((r==TXSIZE||r==RXSIZE)?x!=3:1)))return -1;
 MmioWrite8(s->Host->Board.Controller+r,x);return healthy(s)?0:-1;
}
static int w16(void*v,uint16_t r,uint16_t x){P13_BOARD_HOST_FIFO*s=v;
 if(!healthy(s)||((r==TXADDR)?x!=0:((r==RXADDR)?(x!=0&&x!=8):1)))return -1;
 MmioWrite16(s->Host->Board.Controller+r,x);return healthy(s)?0:-1;
}
EFI_STATUS P13BoardHostPrepareKeyboardFifo(P13_BOARD_HOST_FIFO*s){
 CONST P13_FIFO_REQUEST Request[2]={{0,P13_FIFO_SHARED,0,64},{1,P13_FIFO_RX,0,64}};
 P13_FIFO_IO Io;P13_FIFO_APPLY_RESULT Result;
 if(!s||s->Configured||s->Fault||s->Capacity<128||s->Capacity>65536||!healthy(s))return EFI_INVALID_PARAMETER;
 Io.ctx=s;Io.read8=r8;Io.read16=r16;Io.write8=w8;Io.write16=w16;
 Result=P13MusbApplyFifo(&Io,Request,2,s->Capacity,16);
 if(Result!=P13_FIFO_APPLY_OK||!healthy(s)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 s->Configured=TRUE;return EFI_SUCCESS;
}
