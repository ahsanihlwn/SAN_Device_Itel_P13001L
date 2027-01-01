/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include "UsbBoardHostRx.h"
enum { INDEX=0x0e, RXCSR=0x16, RXCOUNT=0x18, FIFO=0x20, INTRRX=0x04 };
static int select_rx(P13_BOARD_HOST_RX *s){
 if(!s||!s->Ready||s->Fault||!P13BoardHostPioHealthy(s->Host)){if(s)s->Fault=TRUE;return 0;}
 MmioWrite8(s->Host->Board.Controller+INDEX,s->Endpoint);
 if(MmioRead8(s->Host->Board.Controller+INDEX)!=s->Endpoint){s->Fault=TRUE;return 0;}
 return 1;
}
static uint16_t csr(void *v){P13_BOARD_HOST_RX*s=v;
 uint16_t irq,bit;
 if(!select_rx(s))return 0;
 bit=(uint16_t)(1u<<s->Endpoint);
 irq=MmioRead16(s->Host->Board.Controller+INTRRX);
 if(irq&bit){
  if(!s->TokenPending){s->Fault=TRUE;return 0;}
  /* Stock MTK interrupt handler uses a barrier then W1C. Acknowledge only
   * the endpoint owned here; leave every other endpoint untouched. */
  MemoryFence();MmioWrite16(s->Host->Board.Controller+INTRRX,bit);
 }
 return MmioRead16(s->Host->Board.Controller+RXCSR);
}
static uint16_t count(void *v){P13_BOARD_HOST_RX*s=v;
 if(!select_rx(s))return 0;return MmioRead16(s->Host->Board.Controller+RXCOUNT);
}
static uint8_t fifo(void *v){P13_BOARD_HOST_RX*s=v;
 if(!select_rx(s))return 0;return MmioRead8(s->Host->Board.Controller+FIFO+4u*s->Endpoint);
}
static void write_csr(void *v,uint16_t value){P13_BOARD_HOST_RX*s=v;
 if(!select_rx(s))return;
 if(value==0x1020u){if(s->TokenPending){s->Fault=TRUE;return;}s->TokenPending=TRUE;}
 else s->TokenPending=FALSE;
 MmioWrite16(s->Host->Board.Controller+RXCSR,value);
}
EFI_STATUS P13BoardHostRxOpen(P13_BOARD_HOST_RX *s,P13_BOARD_HOST_PIO *host,UINT8 ep){
 if(!s||!host||!ep||ep>15||s->Ready||s->Fault)return EFI_INVALID_PARAMETER;
 if(!P13BoardHostPioHealthy(host))return EFI_NOT_READY;
 s->Host=host;s->Endpoint=ep;s->Ready=TRUE;
 s->Io.context=s;s->Io.rxcsr=csr;s->Io.count=count;s->Io.fifo=fifo;s->Io.write_rxcsr=write_csr;
 /* Do not take ownership of an endpoint with a packet/request already active. */
 if(csr(s)!=0||s->Fault||
    (MmioRead16(host->Board.Controller+INTRRX)&(1u<<ep))){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 return EFI_SUCCESS;
}
int P13BoardHostRxHealthy(VOID *v){P13_BOARD_HOST_RX*s=v;
 return s&&s->Ready&&!s->Fault&&P13BoardHostPioHealthy(s->Host);
}
int P13BoardHostRxAbort(VOID *v){P13_BOARD_HOST_RX*s=v;uint16_t after,irq;
 if(!select_rx(s))return -1;
 /* REA musb_cleanup_urb for non-EP0 IN uses two 0x11 writes then readback.
  * It comments that RX IRQ can remain pending; do not silently clear it. */
 MmioWrite16(s->Host->Board.Controller+RXCSR,0x11);
 if(!P13BoardHostRxHealthy(s)){s->Fault=TRUE;return -1;}
 MmioWrite16(s->Host->Board.Controller+RXCSR,0x11);
 after=MmioRead16(s->Host->Board.Controller+RXCSR);
 irq=MmioRead16(s->Host->Board.Controller+INTRRX);
 if(!P13BoardHostRxHealthy(s)||(after&0xe16du)||(irq&(1u<<s->Endpoint))){s->Fault=TRUE;return -1;}
 s->TokenPending=FALSE;
 return 0;
}
