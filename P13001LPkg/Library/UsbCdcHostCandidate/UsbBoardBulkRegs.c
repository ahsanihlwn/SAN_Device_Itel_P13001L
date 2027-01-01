/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include "UsbBoardBulkRegs.h"
static int valid(P13_BOARD_BULK_REGS *s){
 if(!s||!s->Open||s->Fault||!s->Host||!s->EndpointAndFifoValid||
    !P13BoardHostPioHealthy(s->Host)||s->EndpointAndFifoValid(s->Context,s->Endpoint,s->Input?1:0)!=1){if(s)s->Fault=TRUE;return 0;}
 return 1;
}
static uint8_t r8(void*v,uint16_t r){P13_BOARD_BULK_REGS*s=v;
 if(!s||!valid(s)||!s->Input||r!=(uint16_t)(0x20+4*s->Endpoint)){if(s)s->Fault=TRUE;return 0;}
 return MmioRead8(s->Host->Board.Controller+r);
}
static uint16_t r16(void*v,uint16_t r){P13_BOARD_BULK_REGS*s=v;
 if(!s||!valid(s)||!(r==(s->Input?4:2)||r==(s->Input?0x16:0x12)||(s->Input&&r==0x18))){if(s)s->Fault=TRUE;return 0;}
 return MmioRead16(s->Host->Board.Controller+r);
}
static void w8(void*v,uint16_t r,uint8_t x){P13_BOARD_BULK_REGS*s=v;
 if(!s||!valid(s)||!((r==0x0e&&x==s->Endpoint)||(!s->Input&&r==(uint16_t)(0x20+4*s->Endpoint)))){if(s)s->Fault=TRUE;return;}
 MmioWrite8(s->Host->Board.Controller+r,x);
 if(r==0x0e&&(!valid(s)||MmioRead8(s->Host->Board.Controller+r)!=x||!valid(s)))s->Fault=TRUE;
}
static void w16(void*v,uint16_t r,uint16_t x){P13_BOARD_BULK_REGS*s=v;int allowed=0;
 if(!s||!valid(s))return;
 if(r==(s->Input?4:2))allowed=x==(uint16_t)(1u<<s->Endpoint);
 else if(!s->Input&&r==0x12)allowed=(x==0xa7)||((x&8)&&!(x&0x9401));
 else if(s->Input&&r==0x16)allowed=(x==0x20||x==0x11||((x&0x4c)==0x4c&&!(x&~0x064eu)));
 if(!allowed){s->Fault=TRUE;return;}MmioWrite16(s->Host->Board.Controller+r,x);
}
static uint32_t r32(void*v,uint16_t r){P13_BOARD_BULK_REGS*s=v;
 if(!s||!valid(s)||r!=(s->Input?0x80:0x84)){if(s)s->Fault=TRUE;return 0;}
 return MmioRead32(s->Host->Board.Controller+r);
}
static void w32(void*v,uint16_t r,uint32_t x){P13_BOARD_BULK_REGS*s=v;uint32_t mask;
 if(!s||!valid(s))return;mask=(1u<<s->Endpoint)|(1u<<(16u+s->Endpoint));
 if(r!=(s->Input?0x80:0x84)||(x&~mask)){s->Fault=TRUE;return;}
 MmioWrite32(s->Host->Board.Controller+r,x);
}
static void delay(void*v,uint32_t us){P13_BOARD_BULK_REGS*s=v;
 if(!s||!valid(s)||us>10){if(s)s->Fault=TRUE;return;}MicroSecondDelay(us);
}
EFI_STATUS P13BoardBulkRegsOpen(P13_BOARD_BULK_REGS*s,P13_BOARD_HOST_PIO*host,VOID*ctx,int (*guard)(VOID*,UINT8,int),UINT8 ep,BOOLEAN input){
 if(!s||!host||!guard||!ep||ep>15||input>1||s->Open||s->Fault)return EFI_INVALID_PARAMETER;
 if(!P13BoardHostPioHealthy(host)||guard(ctx,ep,input?1:0)!=1)return EFI_NOT_READY;
 s->Host=host;s->Context=ctx;s->EndpointAndFifoValid=guard;s->Endpoint=ep;s->Input=input;s->Open=TRUE;
 s->Registers.context=s;s->Registers.read8=r8;s->Registers.read16=r16;s->Registers.write8=w8;s->Registers.write16=w16;s->Registers.delay_us=delay;
 s->Toggle.ctx=s;s->Toggle.read32=r32;s->Toggle.write32=w32;return EFI_SUCCESS;
}
int P13BoardBulkRegsHealthy(VOID*v){return valid((P13_BOARD_BULK_REGS*)v);}
