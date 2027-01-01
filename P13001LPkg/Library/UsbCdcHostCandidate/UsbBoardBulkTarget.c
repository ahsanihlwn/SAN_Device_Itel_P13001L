/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardBulkTarget.h"
static int valid(void*v){return P13BoardBulkPipeHealthy(v);}
static int reg16(P13_BOARD_BULK_PIPE*s,uint16_t r){uint16_t ep=s->Board.Endpoint;
 return r==(s->Board.Input?0x14:0x10)||r==(s->Board.Input?0x16:0x12)||
 r==(uint16_t)((s->Board.Input?0x484:0x480)+8u*ep)||r==(uint16_t)((s->Board.Input?0x486:0x482)+8u*ep);
}
static uint8_t r8(void*v,uint16_t r){P13_BOARD_BULK_PIPE*s=v;
 if(!valid(s)||!(r==1||r==0x0e||r==(s->Board.Input?0x1c:0x1a)||r==(s->Board.Input?0x1d:0x1b))){if(s)s->Fault=TRUE;return 0;}
 return MmioRead8(s->Board.Host->Board.Controller+r);
}
static uint16_t r16(void*v,uint16_t r){P13_BOARD_BULK_PIPE*s=v;
 if(!valid(s)||!reg16(s,r)){if(s)s->Fault=TRUE;return 0;}return MmioRead16(s->Board.Host->Board.Controller+r);
}
static void w8(void*v,uint16_t r,uint8_t x){P13_BOARD_BULK_PIPE*s=v;
 if(!valid(s)||!((r==0x0e&&x<=15)||r==(s->Board.Input?0x1c:0x1a)||r==(s->Board.Input?0x1d:0x1b))){if(s)s->Fault=TRUE;return;}
 MmioWrite8(s->Board.Host->Board.Controller+r,x);
}
static void w16(void*v,uint16_t r,uint16_t x){P13_BOARD_BULK_PIPE*s=v;
 if(!valid(s)||!reg16(s,r)||r==(s->Board.Input?0x16:0x12)){if(s)s->Fault=TRUE;return;}
 MmioWrite16(s->Board.Host->Board.Controller+r,x);
}
P13_TARGET_RESULT P13BoardBulkPipeTarget(P13_BOARD_BULK_PIPE*s,P13_USB_SPEED speed,UINT8 device_ep,
 UINT8 address,UINT16 packet,int root_hs,UINT8 parent,UINT8 tt,UINT8 port,int multi){
 P13_MUSB_REG_IO io;P13_TARGET_RESULT r;uint16_t pending;
 if(!s||!valid(s)||s->Bridge.active||s->Event.armed||s->Tx.active||s->Rx.active)return P13_TARGET_REJECT;
 pending=MmioRead16(s->Board.Host->Board.Controller+(s->Board.Input?4:2));
 if(!valid(s)||(pending&(1u<<s->Board.Endpoint)))return P13_TARGET_REJECT;
 io.context=s;io.read8=r8;io.read16=r16;io.write8=w8;io.write16=w16;io.delay_us=NULL;
 r=P13MusbApplyBulkTarget(&io,valid,s,s->Board.Endpoint,s->Board.Input?1:0,speed,device_ep,address,
                          packet,root_hs,parent,tt,port,multi);
 if(s->Fault||r==P13_TARGET_UNCERTAIN){s->Fault=TRUE;return P13_TARGET_UNCERTAIN;}return r;
}
