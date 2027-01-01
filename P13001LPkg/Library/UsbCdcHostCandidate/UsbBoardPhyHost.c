/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include "UsbBoardPhyHost.h"
static int valid(P13_BOARD_PHY_HOST*s){
 if(!s||s->Fault||!s->ExclusiveAndSafe||s->ExclusiveAndSafe(s->Context)!=1){if(s)s->Fault=TRUE;return 0;}
 return 1;
}
static uint32_t read_phy(void*v){P13_BOARD_PHY_HOST*s=v;uint32_t x;
 if(!valid(s))return 0;MemoryFence();x=MmioRead32(s->Board.Phy+0x6c);MemoryFence();return x;
}
static void write_phy(void*v,uint32_t x){P13_BOARD_PHY_HOST*s=v;
 if(!valid(s))return;MemoryFence();MmioWrite32(s->Board.Phy+0x6c,x);MemoryFence();
}
static void wait_phy(void*v,uint32_t us){P13_BOARD_PHY_HOST*s=v;
 if(us!=5000||!valid(s)){s->Fault=TRUE;return;}MicroSecondDelay(us);if(!valid(s))s->Fault=TRUE;
}
static int prepare(void*v){P13_BOARD_PHY_HOST*s=v;uint32_t before,after;UINT8 devctl;
 if(!valid(s))return -1;
 /* The shipped do_host_work clears DEVCTL.SESSION before mode 0 and sets it
  * after the 5 ms wait, immediately before phy_set_mode_ext(host). */
 devctl=MmioRead8(s->Board.Controller+0x60);
 if(devctl&1u){s->Fault=TRUE;return -1;}
 MmioWrite8(s->Board.Controller+0x60,(UINT8)(devctl|1u));MemoryFence();
 if(!valid(s)||!(MmioRead8(s->Board.Controller+0x60)&1u)){s->Fault=TRUE;return -1;}
 /* Stock u2_phy_instance_set_mode: host, submode 0, no special settings.
  * No host-property writes occur when those FDT properties are absent. */
 before=read_phy(s);after=(before&~2u)|0x200u;write_phy(s,after);
 if(!valid(s)||read_phy(s)!=after){s->Fault=TRUE;return -1;}return 0;
}
EFI_STATUS P13BoardPhyHostEnter(P13_BOARD_PHY_HOST*s,CONST VOID*fdt,UINT32 size,
 int (*guard)(VOID *),VOID*context,int absent,UINT32 expected){P13_PHY_IO io;EFI_STATUS status;
 if(!s||!fdt||!guard||s->Lease.initialized||s->Fault||absent!=1)return EFI_INVALID_PARAMETER;
 status=UsbReadBoard(fdt,size,&s->Board);if(EFI_ERROR(status))return status;
 s->Context=context;s->ExclusiveAndSafe=guard;if(!valid(s))return EFI_NOT_READY;
 if((MmioRead32(s->Board.Infra+0xac)&BIT1)||(MmioRead32(s->Board.Top+0xa0)&BIT31))return EFI_NOT_READY;
 if(MmioRead8(s->Board.Controller+0x60)&1u)return EFI_NOT_READY;
 io.ctx=s;io.read=read_phy;io.write=write_phy;io.delay_us=wait_phy;
 if(!P13PhyHostLeaseInit(&s->Lease,&io)||!P13PhyHostLeaseEnterPrepared(&s->Lease,expected,prepare,s)||s->Fault){
  if(s->Fault)s->Lease.quarantined=1;return EFI_DEVICE_ERROR;
 }
 return EFI_SUCCESS;
}
EFI_STATUS P13BoardPhyHostLeave(P13_BOARD_PHY_HOST*s){
 if(!s||s->Fault||!s->Lease.active)return EFI_NOT_READY;
 if(!valid(s)||(MmioRead8(s->Board.Controller+0x60)&1u))return EFI_NOT_READY;
 if(!P13PhyHostLeaseLeave(&s->Lease)||s->Fault){s->Fault=TRUE;return EFI_DEVICE_ERROR;}return EFI_SUCCESS;
}
