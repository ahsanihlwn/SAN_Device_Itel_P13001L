/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include "UsbBoardHostPio.h"

/* DEVCTL.HOSTMODE and the EP0 offsets are supported by the stock MUSB code
 * and earlier REA; no generic mapping is inferred from device memory. */
enum { DEVCTL=0x60, HOSTMODE=0x04, POWER=0x01, INDEX=0x0e, FIFO0=0x20,
       CSR0=0x12, COUNT0=0x18, INTRTX=0x02, TYPE0=0x1a, TXFUNC=0x480, TXHUB=0x482 };
static int valid(P13_BOARD_HOST_PIO *s) {
 if(!s||!s->Ready||s->Fault||!s->OwnerAndPowerValid||
    s->OwnerAndPowerValid(s->OwnerContext)!=1){if(s)s->Fault=TRUE;return 0;}
 if(!(MmioRead8(s->Board.Controller+DEVCTL)&HOSTMODE)){s->Fault=TRUE;return 0;}
 return 1;
}
static uint8_t r8(void *v,uint16_t reg){P13_BOARD_HOST_PIO*s=v;
 if((reg!=COUNT0&&reg!=FIFO0&&reg!=POWER&&reg!=INDEX&&reg!=TYPE0)||!valid(s)){s->Fault=TRUE;return 0;}
 return MmioRead8(s->Board.Controller+reg);
}
static uint16_t r16(void *v,uint16_t reg){P13_BOARD_HOST_PIO*s=v;
 if((reg!=CSR0&&reg!=INTRTX&&reg!=TXFUNC&&reg!=TXHUB)||!valid(s)){s->Fault=TRUE;return 0;}
 return MmioRead16(s->Board.Controller+reg);
}
static void w8(void *v,uint16_t reg,uint8_t value){P13_BOARD_HOST_PIO*s=v;
 if((reg!=FIFO0&&(reg!=INDEX||value>15)&&
     (reg!=TYPE0||(value!=0x40&&value!=0x80&&value!=0xc0)))||!valid(s)){s->Fault=TRUE;return;}
 MmioWrite8(s->Board.Controller+reg,value);
}
static void w16(void *v,uint16_t reg,uint16_t value){P13_BOARD_HOST_PIO*s=v;
 if((reg!=CSR0&&reg!=TXFUNC&&reg!=TXHUB&&(reg!=INTRTX||value!=1))||!valid(s)){s->Fault=TRUE;return;}
 MmioWrite16(s->Board.Controller+reg,value);
}
static void delay(void *v,uint32_t us){P13_BOARD_HOST_PIO*s=v;
 if(us>10||!valid(s)){s->Fault=TRUE;return;}MicroSecondDelay(us);
}
EFI_STATUS P13BoardHostPioOpen(P13_BOARD_HOST_PIO *s,CONST VOID *fdt,UINT32 size,
                              int (*guard)(VOID *),VOID *context){
 EFI_STATUS status;
 if(!s||!fdt||!guard||s->Ready||s->Fault)return EFI_INVALID_PARAMETER;
 status=UsbReadBoard(fdt,size,&s->Board);if(EFI_ERROR(status))return status;
 if(guard(context)!=1)return EFI_NOT_READY;
 /* Clock gates were checked by the native-tested bridge constructor. */
 if((MmioRead32(s->Board.Infra+0xac)&BIT1)||(MmioRead32(s->Board.Top+0xa0)&BIT31))return EFI_NOT_READY;
 if(!(MmioRead8(s->Board.Controller+DEVCTL)&HOSTMODE))return EFI_NOT_READY;
 s->OwnerContext=context;s->OwnerAndPowerValid=guard;s->Ready=TRUE;
 s->Registers.context=s;s->Registers.read8=r8;s->Registers.read16=r16;
 s->Registers.write8=w8;s->Registers.write16=w16;s->Registers.delay_us=delay;
 if(!P13MusbPioInit(&s->Pio,&s->Registers,&s->Control)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 return EFI_SUCCESS;
}
int P13BoardHostPioHealthy(VOID *v){return valid((P13_BOARD_HOST_PIO *)v);}
/* Async engine passes Control.context, which is the embedded Pio. */
int P13BoardHostPioStopped(VOID *v){P13_MUSB_PIO*p=v;P13_BOARD_HOST_PIO*s;
 if(!p)return 0;s=p->regs.context;
 if(!valid(s))return 0;
 return P13MusbPioStopped(p)&&!s->Fault;
}
P13_TARGET_RESULT P13BoardHostPioTarget(P13_BOARD_HOST_PIO *s,
                                        CONST P13_MUSB_EP0_TARGET *target,int high){
 P13_TARGET_RESULT result;
 if(!valid(s)||!P13BoardHostPioStopped(&s->Pio))return P13_TARGET_REJECT;
 result=P13MusbApplyEp0Target(&s->Registers,target,high);
 if(s->Fault||result==P13_TARGET_UNCERTAIN){s->Fault=TRUE;return P13_TARGET_UNCERTAIN;}
 return result;
}
