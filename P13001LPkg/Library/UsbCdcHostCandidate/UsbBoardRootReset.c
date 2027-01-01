/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardRootReset.h"
#include "../MusbRootPort/MusbRootPort.h"
#include "../MusbHostControlLib/MusbPlatformReset.h"

static int valid(P13_BOARD_ROOT_RESET *s){
 if(!s||s->Fault||!s->Host||P13BoardHostPioHealthy(s->Host)!=1){if(s)s->Fault=TRUE;return 0;}
 return 1;
}
static int quiet(void *v){P13_BOARD_ROOT_RESET*s=v;
 return valid(s)&&s->Quiescent(s->Context)==1&&P13BoardHostPioStopped(&s->Host->Pio)==1;
}
static int reg16(uint16_t r){return r==0x74||(r>=0x204&&r<=0x274&&((r-0x204)%0x10)==0);}
static int r16(void *v,uint16_t r,uint16_t *out){P13_BOARD_ROOT_RESET*s=v;
 if(!out||!reg16(r)||!valid(s))return -1;*out=MmioRead16(s->Host->Board.Controller+r);return 0;
}
static int w16(void *v,uint16_t r,uint16_t x){P13_BOARD_ROOT_RESET*s=v;
 if(!reg16(r)||!valid(s))return -1;MmioWrite16(s->Host->Board.Controller+r,x);return 0;
}
static int r32(void *v,uint16_t r,uint32_t *out){P13_BOARD_ROOT_RESET*s=v;
 if(!out||r!=0x204||!valid(s))return -1;*out=MmioRead32(s->Host->Board.Controller+r);return 0;
}
static int w32(void *v,uint16_t r,uint32_t x){P13_BOARD_ROOT_RESET*s=v;
 if(r!=0x204||!valid(s))return -1;MmioWrite32(s->Host->Board.Controller+r,x);return 0;
}
static int platform(void *v){P13_BOARD_ROOT_RESET*s=v;P13_MUSB_PLATFORM_RESET_IO io;
 io.context=s;io.quiescent=quiet;io.read16=r16;io.write16=w16;io.read32=r32;io.write32=w32;
 if(P13MusbPlatformReset(&io)!=P13_PLATFORM_RESET_OK){s->Fault=TRUE;return -1;}return 0;
}
static uint8_t power(void *v){P13_BOARD_ROOT_RESET*s=v;
 if(!valid(s))return 0;return MmioRead8(s->Host->Board.Controller+1);
}
static int write_power(void *v,uint8_t x){P13_BOARD_ROOT_RESET*s=v;
 if(!valid(s))return -1;MmioWrite8(s->Host->Board.Controller+1,x);return valid(s)?0:-1;
}
static int attached(void *v){P13_BOARD_ROOT_RESET*s=v;int result;
 if(!valid(s))return -1;result=s->Attached(s->Context);
 if(result!=0&&result!=1){s->Fault=TRUE;return -1;}return result;
}
static void delay(void *v,uint32_t ms){P13_BOARD_ROOT_RESET*s=v;UINT64 start,last,now;unsigned ticks=0;
 if(!valid(s)||ms>1000){s->Fault=TRUE;return;}start=last=s->NowMs(s->Context);
 while(!s->Fault){now=s->NowMs(s->Context);
  if(now<last||++ticks>4096){s->Fault=TRUE;return;}last=now;
  if(now-start>=ms)return;
  if(s->ServiceAndWait(s->Context)||!valid(s))s->Fault=TRUE;
 }
}
int P13BoardRootReset(VOID *v,P13_ENUM_SPEED *speed){P13_BOARD_ROOT_RESET*s=v;P13_ROOT_IO io;int high;uint8_t devctl;
 if(!s||!speed||!s->NowMs||!s->ServiceAndWait||!s->Attached||!s->Quiescent||!valid(s))return -1;
 io.ctx=s;io.platform_reset=platform;io.read_power=power;io.write_power=write_power;io.delay_ms=delay;io.attached=attached;
 if(P13MusbRootReset(&io,&high)!=P13_ROOT_OK||!valid(s)){s->Fault=TRUE;return -1;}
 devctl=MmioRead8(s->Host->Board.Controller+0x60);
 if((devctl&0x20)&&high){s->Fault=TRUE;return -1;}
 *speed=high?P13_ENUM_HIGH:((devctl&0x20)?P13_ENUM_LOW:P13_ENUM_FULL);return 0;
}
