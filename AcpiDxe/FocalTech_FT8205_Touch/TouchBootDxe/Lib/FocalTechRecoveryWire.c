/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechRecoveryWire.h"
#include "FocalTechFw.h"
#include "../FocalTechWireLib/FocalTechWire.h"
int P13FtsRecoveryWireRead(void *context,uint8_t cmd,uint8_t *out,uint32_t n) {
 P13_FTS_RECOVERY_WIRE *w=context;const uint8_t *payload;uint32_t i,total;int exchanged;
 if(!w || !w->Exchange || !w->StallUs || !w->Tx || !w->Rx || !out || !n || n>65535u)return 0;
 total=n+9u;if(total>w->Capacity)return 0;
 for(i=0;i<total;i++){w->Tx[i]=0;w->Rx[i]=0;}
 w->Tx[0]=cmd;w->Tx[1]=0xa0;w->Tx[2]=(uint8_t)(n>>8);w->Tx[3]=(uint8_t)n;
 exchanged=w->Exchange(w->Context,w->Tx,w->Rx,total);
 w->StallUs(w->Context,150);
 if(!exchanged ||
    P13TouchSpiReadPayload(w->Rx,total,n,&payload)!=P13_TOUCH_OK)return 0;
 for(i=0;i<n;i++)out[i]=payload[i];
 return 1;
}
int P13FtsRecoveryWireWrite(void *context,uint8_t cmd,const uint8_t *data,uint32_t n) {
 P13_FTS_RECOVERY_WIRE *w=context;size_t total;uint32_t i;int exchanged;
 if(!w || !w->Exchange || !w->StallUs || !w->Tx || !w->Rx ||
    !P13FtsBuildWrite(cmd,data,n,w->Tx,w->Capacity,&total))return 0;
 for(i=0;i<total;i++)w->Rx[i]=0;
 exchanged=w->Exchange(w->Context,w->Tx,w->Rx,(uint32_t)total);
 w->StallUs(w->Context,150);
 return exchanged && !(w->Rx[3]&0xa0u);
}
