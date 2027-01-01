/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardHostRxTarget.h"
enum {INDEX=0x0e,RXMAXP=0x14,RXCSR=0x16,RXTYPE=0x1c,RXINTERVAL=0x1d,
      INTRRX=0x04,RXFUNC=0x484,RXHUB=0x486};
static int valid(P13_BOARD_HOST_RX *s){if(!P13BoardHostRxHealthy(s)){if(s)s->Fault=TRUE;return 0;}return 1;}
static int fn(P13_BOARD_HOST_RX*s,uint16_t r){return r==RXFUNC+8u*s->Endpoint||r==RXHUB+8u*s->Endpoint;}
static uint8_t r8(void*v,uint16_t r){P13_BOARD_HOST_RX*s=v;
 if((r!=INDEX&&r!=RXTYPE&&r!=RXINTERVAL)||!valid(s)){s->Fault=TRUE;return 0;}
 return MmioRead8(s->Host->Board.Controller+r);
}
static uint16_t r16(void*v,uint16_t r){P13_BOARD_HOST_RX*s=v;
 if((r!=RXCSR&&r!=RXMAXP&&!fn(s,r))||!valid(s)){s->Fault=TRUE;return 0;}
 return MmioRead16(s->Host->Board.Controller+r);
}
static void w8(void*v,uint16_t r,uint8_t x){P13_BOARD_HOST_RX*s=v;
 if((r!=RXTYPE&&r!=RXINTERVAL&&(r!=INDEX||x>15))||!valid(s)){s->Fault=TRUE;return;}
 MmioWrite8(s->Host->Board.Controller+r,x);
}
static void w16(void*v,uint16_t r,uint16_t x){P13_BOARD_HOST_RX*s=v;
 if((r!=RXMAXP&&!fn(s,r))||!valid(s)){s->Fault=TRUE;return;}
 MmioWrite16(s->Host->Board.Controller+r,x);
}
P13_TARGET_RESULT P13BoardHostRxTarget(P13_BOARD_HOST_RX *s,UINT8 address,
                                       UINT16 hub,CONST P13_MUSB_INTERRUPT_TARGET *target){
 P13_MUSB_REG_IO io;P13_TARGET_RESULT result;
 if(!valid(s)||s->TokenPending)return P13_TARGET_REJECT;
 if(MmioRead16(s->Host->Board.Controller+INTRRX)&(1u<<s->Endpoint))return P13_TARGET_REJECT;
 io.context=s;io.read8=r8;io.read16=r16;io.write8=w8;io.write16=w16;io.delay_us=NULL;
 result=P13MusbApplyRxTarget(&io,s->Endpoint,address,hub,target);
 if(s->Fault||result==P13_TARGET_UNCERTAIN){s->Fault=TRUE;return P13_TARGET_UNCERTAIN;}
 return result;
}
