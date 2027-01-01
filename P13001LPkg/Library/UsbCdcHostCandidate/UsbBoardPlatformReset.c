/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardPlatformReset.h"
#include "../MusbHostControlLib/MusbPlatformReset.h"
static int valid(P13_BOARD_PLATFORM_RESET*s){
 if(!s||!s->Open||s->Fault||!s->ExclusiveAndQuiescent||s->ExclusiveAndQuiescent(s->Context)!=1){if(s)s->Fault=TRUE;return 0;}return 1;
}
static int quiet(void*v){return valid(v);}
static int allowed16(uint16_t r){return r==0x74||(r>=0x204&&r<=0x274&&((r-0x204)%0x10)==0);}
static int r16(void*v,uint16_t r,uint16_t*out){P13_BOARD_PLATFORM_RESET*s=v;
 if(!out||!allowed16(r)||!valid(s))return -1;*out=MmioRead16(s->Board.Controller+r);return valid(s)?0:-1;
}
static int w16(void*v,uint16_t r,uint16_t x){P13_BOARD_PLATFORM_RESET*s=v;UINT16 before;
 if(!allowed16(r)||!valid(s))return -1;
 if(r==0x74){before=MmioRead16(s->Board.Controller+r);if(x!=(UINT16)(before|3U))return -1;}
 else if(x!=0)return -1;
 MmioWrite16(s->Board.Controller+r,x);return valid(s)?0:-1;
}
static int r32(void*v,uint16_t r,uint32_t*out){P13_BOARD_PLATFORM_RESET*s=v;
 if(!out||r!=0x204||!valid(s))return -1;*out=MmioRead32(s->Board.Controller+r);return valid(s)?0:-1;
}
static int w32(void*v,uint16_t r,uint32_t x){P13_BOARD_PLATFORM_RESET*s=v;UINT32 before;
 if(r!=0x204||!valid(s))return -1;before=MmioRead32(s->Board.Controller+r);
 if((x!= (before|0x600U))&&(x!=(before|0x4000U)))return -1;
 MmioWrite32(s->Board.Controller+r,x);return valid(s)?0:-1;
}
EFI_STATUS P13BoardPlatformResetOpen(P13_BOARD_PLATFORM_RESET*s,CONST VOID*Fdt,UINT32 FdtSize,
 VOID*Context,int (*Guard)(VOID *)){
 EFI_STATUS Status;
 if(!s||!Fdt||!FdtSize||!Guard||s->Open||s->Fault)return EFI_INVALID_PARAMETER;
 Status=UsbReadBoard(Fdt,FdtSize,&s->Board);if(EFI_ERROR(Status))return Status;
 s->Context=Context;s->ExclusiveAndQuiescent=Guard;s->Open=TRUE;if(!valid(s))return EFI_NOT_READY;
 return EFI_SUCCESS;
}
int P13BoardPlatformResetRun(VOID*Context){P13_BOARD_PLATFORM_RESET*s=Context;P13_MUSB_PLATFORM_RESET_IO Io;
 if(!s||!valid(s))return -1;
 Io.context=s;Io.quiescent=quiet;Io.read16=r16;Io.write16=w16;Io.read32=r32;Io.write32=w32;
 if(P13MusbPlatformReset(&Io)!=P13_PLATFORM_RESET_OK||!valid(s)){s->Fault=TRUE;return -1;}return 0;
}
