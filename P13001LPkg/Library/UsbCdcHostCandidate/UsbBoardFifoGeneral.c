/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardFifoGeneral.h"
#include "../MusbHostControlLib/MusbFifoApply.h"
enum {INDEX=0x0e,TXSIZE=0x62,RXSIZE=0x63,TXADDR=0x64,RXADDR=0x66};
static int healthy(P13_BOARD_FIFO_PREP*s){
 if(!s||s->Fault||!s->Open||!s->DetachedOwnerValid||!s->QuiescentAndCapacityVerified||
    s->DetachedOwnerValid(s->Context)!=1||s->QuiescentAndCapacityVerified(s->Context,s->Capacity)!=1){if(s)s->Fault=TRUE;return 0;}return 1;
}
static int r8(void*v,uint16_t reg,uint8_t*out){P13_BOARD_FIFO_PREP*s=v;
 if(!out||!healthy(s)||(reg!=INDEX&&reg!=TXSIZE&&reg!=RXSIZE))return -1;
 *out=MmioRead8(s->Board.Controller+reg);return healthy(s)?0:-1;
}
static int r16(void*v,uint16_t reg,uint16_t*out){P13_BOARD_FIFO_PREP*s=v;
 if(!out||!healthy(s)||(reg!=TXADDR&&reg!=RXADDR))return -1;
 *out=MmioRead16(s->Board.Controller+reg);return healthy(s)?0:-1;
}
static int w8(void*v,uint16_t reg,uint8_t value){P13_BOARD_FIFO_PREP*s=v;uint8_t ep;
 if(!healthy(s))return -1;
 if(reg==INDEX){if(value>15)return -1;MmioWrite8(s->Board.Controller+reg,value);
  return healthy(s)&&MmioRead8(s->Board.Controller+reg)==value&&healthy(s)?0:-1;}
 ep=MmioRead8(s->Board.Controller+INDEX);if(!healthy(s))return -1;
 if(!((reg==TXSIZE&&((ep==0&&value==3)||(ep==1&&value==6)))||
      (reg==RXSIZE&&((ep==0&&value==3)||(ep==1&&value==6)||((ep==2||ep==3)&&value==3)))))return -1;
 MmioWrite8(s->Board.Controller+reg,value);return healthy(s)?0:-1;
}
static int w16(void*v,uint16_t reg,uint16_t value){P13_BOARD_FIFO_PREP*s=v;uint8_t ep;
 if(!healthy(s))return -1;ep=MmioRead8(s->Board.Controller+INDEX);if(!healthy(s))return -1;
 if(!((reg==TXADDR&&((ep==0&&value==0)||(ep==1&&value==8)))||
      (reg==RXADDR&&((ep==0&&value==0)||(ep==1&&value==72)||(ep==2&&value==136)||(ep==3&&value==144)))))return -1;
 MmioWrite16(s->Board.Controller+reg,value);return healthy(s)?0:-1;
}
EFI_STATUS P13BoardFifoPrepGeneral(P13_BOARD_FIFO_PREP*s){
 CONST P13_FIFO_REQUEST req[5]={{0,P13_FIFO_SHARED,0,64},{1,P13_FIFO_TX,0,512},
  {1,P13_FIFO_RX,0,512},{2,P13_FIFO_RX,0,64},{3,P13_FIFO_RX,0,64}};
 P13_FIFO_IO io;P13_FIFO_APPLY_RESULT result;
 if(!s||s->Configured||s->Fault||s->Capacity<1216||s->Capacity>65536||!healthy(s))return EFI_INVALID_PARAMETER;
 io.ctx=s;io.read8=r8;io.read16=r16;io.write8=w8;io.write16=w16;
 result=P13MusbApplyFifo(&io,req,5,s->Capacity,16);
 if(result!=P13_FIFO_APPLY_OK||!healthy(s)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 s->Configured=TRUE;return EFI_SUCCESS;
}
