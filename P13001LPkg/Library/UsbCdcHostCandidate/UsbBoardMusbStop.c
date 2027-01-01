/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardMusbStop.h"
static int valid(P13_BOARD_MUSB_STOP*s){
 if(!s||!s->Open||s->Fault||!s->ExclusiveAndQuiescent||s->ExclusiveAndQuiescent(s->Context)!=1){if(s)s->Fault=TRUE;return 0;}return 1;
}
static int owner(void*v){return valid(v);}
static int phy(void*v){P13_BOARD_MUSB_STOP*s=v;return valid(s)?s->LeaveHostPhy(s->Context):-1;}
static int flush(void*v){P13_BOARD_MUSB_STOP*s=v;return valid(s)?s->FlushDma(s->Context):-1;}
static int disable(void*v){P13_BOARD_MUSB_STOP*s=v;return valid(s)?s->PlatformDisable(s->Context):-1;}
static int r8(void*v,uint16_t r,uint8_t*x){P13_BOARD_MUSB_STOP*s=v;
 if(!x||r!=0x60||!valid(s))return -1;*x=MmioRead8(s->Board.Controller+r);return valid(s)?0:-1;
}
static int w8(void*v,uint16_t r,uint8_t x){P13_BOARD_MUSB_STOP*s=v;UINT8 Current;
 if(!valid(s))return -1;
 if(r==0x60){Current=MmioRead8(s->Board.Controller+r);if(x!=(UINT8)(Current&~1U))return -1;}
 else if(!((r==0x0b&&x==0)||(r==0x0a&&x==0xef)))return -1;
 MmioWrite8(s->Board.Controller+r,x);return valid(s)?0:-1;
}
static int w16(void*v,uint16_t r,uint16_t x){P13_BOARD_MUSB_STOP*s=v;
 if(!valid(s)||!(((r==6||r==8)&&x==0)||((r==2||r==4)&&x==0xffff)))return -1;
 MmioWrite16(s->Board.Controller+r,x);return valid(s)?0:-1;
}
static void emergency(void*v){P13_BOARD_MUSB_STOP*s=v;if(s&&s->EmergencyOff)s->EmergencyOff(s->Context);}
EFI_STATUS P13BoardMusbStopOpen(P13_BOARD_MUSB_STOP*s,CONST VOID*Fdt,UINT32 FdtSize,
 VOID*Context,int (*Owner)(VOID *),int (*Phy)(VOID *),int (*Flush)(VOID *),int (*Disable)(VOID *),VOID (*Emergency)(VOID *)){
 EFI_STATUS Status;
 if(!s||!Fdt||!FdtSize||!Owner||!Phy||!Flush||!Disable||!Emergency||s->Open||s->Fault||s->Stop.state!=P13_MUSB_STOP_NEW)return EFI_INVALID_PARAMETER;
 Status=UsbReadBoard(Fdt,FdtSize,&s->Board);if(EFI_ERROR(Status))return Status;
 s->Context=Context;s->ExclusiveAndQuiescent=Owner;s->LeaveHostPhy=Phy;s->FlushDma=Flush;s->PlatformDisable=Disable;s->EmergencyOff=Emergency;s->Open=TRUE;
 if(!valid(s))return EFI_NOT_READY;return EFI_SUCCESS;
}
EFI_STATUS P13BoardMusbStopHost(P13_BOARD_MUSB_STOP*s){P13_MUSB_HOST_STOP_IO Io;
 if(!s||s->Stop.state!=P13_MUSB_STOP_NEW)return EFI_NOT_READY;
 if(!valid(s)){emergency(s);return EFI_NOT_READY;}
 Io.ctx=s;Io.owner_and_quiescent=owner;Io.read8=r8;Io.write8=w8;Io.write16=w16;
 Io.leave_host_phy=phy;Io.flush_dma=flush;Io.platform_disable=disable;Io.emergency_off=emergency;
 if(!P13MusbHostStop(&s->Stop,&Io)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 if(!valid(s)){emergency(s);return EFI_DEVICE_ERROR;}return EFI_SUCCESS;
}
