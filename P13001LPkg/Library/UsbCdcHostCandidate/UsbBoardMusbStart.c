/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardMusbStart.h"
static int valid(P13_BOARD_MUSB_START*s){
 if(!s||!s->Open||s->Fault||!s->OwnerFifoPhyAndPowerValid||s->OwnerFifoPhyAndPowerValid(s->Context)!=1){if(s)s->Fault=TRUE;return 0;}return 1;
}
static int guard(void*v){return valid(v);}
static int enable(void*v){P13_BOARD_MUSB_START*s=v;return valid(s)?s->PlatformEnable(s->Context):-1;}
static int reset(void*v){P13_BOARD_MUSB_START*s=v;return valid(s)?s->PlatformReset(s->Context):-1;}
static int r8(void*v,uint16_t r,uint8_t*x){P13_BOARD_MUSB_START*s=v;
 if(!x||r!=0x74||!valid(s))return -1;*x=MmioRead8(s->Board.Controller+r);return valid(s)?0:-1;
}
static int w8(void*v,uint16_t r,uint8_t x){P13_BOARD_MUSB_START*s=v;
 if(!valid(s)||!((r==0x0b&&x==0)||(r==0x0a&&x==0xef)||
    (r==0x74&&(x&0xc0)==0x80)||(r==1&&x==0x21)))return -1;
 MmioWrite8(s->Board.Controller+r,x);return valid(s)?0:-1;
}
static int w16(void*v,uint16_t r,uint16_t x){P13_BOARD_MUSB_START*s=v;
 if(!valid(s)||!(((r==6||r==8)&&x==0)||((r==2||r==4)&&x==0xffff)))return -1;
 MmioWrite16(s->Board.Controller+r,x);return valid(s)?0:-1;
}
static void emergency(void*v){P13_BOARD_MUSB_START*s=v;if(s&&s->EmergencyOff)s->EmergencyOff(s->Context);}
EFI_STATUS P13BoardMusbStartOpen(P13_BOARD_MUSB_START*s,CONST VOID*Fdt,UINT32 FdtSize,
 VOID*Context,int (*Guard)(VOID *),int (*Enable)(VOID *),int (*Reset)(VOID *),VOID (*Emergency)(VOID *)){
 EFI_STATUS Status;
 if(!s||!Fdt||!FdtSize||!Guard||!Enable||!Reset||!Emergency||s->Open||s->Fault||s->Start.state!=P13_MUSB_START_NEW)return EFI_INVALID_PARAMETER;
 Status=UsbReadBoard(Fdt,FdtSize,&s->Board);if(EFI_ERROR(Status))return Status;
 s->Context=Context;s->OwnerFifoPhyAndPowerValid=Guard;s->PlatformEnable=Enable;s->PlatformReset=Reset;s->EmergencyOff=Emergency;s->Open=TRUE;
 if(!valid(s))return EFI_NOT_READY;return EFI_SUCCESS;
}
EFI_STATUS P13BoardMusbStartHost(P13_BOARD_MUSB_START*s){P13_MUSB_HOST_START_IO Io;
 if(!s||s->Start.state!=P13_MUSB_START_NEW)return EFI_NOT_READY;
 if(!valid(s)){emergency(s);return EFI_NOT_READY;}
 Io.ctx=s;Io.guard=guard;Io.platform_enable=enable;Io.platform_reset=reset;
 Io.read8=r8;Io.write8=w8;Io.write16=w16;Io.emergency_off=emergency;
 if(!P13MusbHostStart(&s->Start,&Io)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 if(!valid(s)){emergency(s);return EFI_DEVICE_ERROR;}
 return EFI_SUCCESS;
}
