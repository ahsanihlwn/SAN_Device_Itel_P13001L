/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Adapter only; the entry point must perform board, clock, hash and guard checks. */
#include "../../Library/MtkSpiPlanLib/MtkSpiLongTransfer.h"
#include "../../Library/FocalTechFwLib/FocalTechRecovery.h"
#include "../../Library/FocalTechFwLib/FocalTechRecoveryWire.h"
typedef struct {
 P13_SPI_PROBE_IO Spi;
 P13_FTS_RECOVERY_WIRE Wire;
 int (*Progress)(void *);
 unsigned int LastCommand,Completed;
} CONTEXT;
static uint8_t Tx[P13_SPI_LONG_MAX_BYTES],Rx[P13_SPI_LONG_MAX_BYTES];
static int Exchange(void *p,const uint8_t *tx,uint8_t *rx,uint32_t n) {
 CONTEXT *c=p;return P13SpiLongTransfer(&c->Spi,tx,rx,n,c->Progress)==P13_SPI_PROBE_OK;
}
static void Stall(void *p,uint32_t us) {CONTEXT *c=p;c->Spi.Stall(c->Spi.Context,us);}
static int Read(void *p,uint8_t cmd,uint8_t *out,uint32_t n) {
 CONTEXT *c=p;int ok;c->LastCommand=cmd;ok=P13FtsRecoveryWireRead(&c->Wire,cmd,out,n);
 if(ok)c->Completed++;return ok;
}
static int Write(void *p,uint8_t cmd,const uint8_t *data,uint32_t n) {
 CONTEXT *c=p;int ok;c->LastCommand=cmd;ok=P13FtsRecoveryWireWrite(&c->Wire,cmd,data,n);
 if(ok)c->Completed++;return ok;
}
int TouchRecoverRun(const unsigned char *fw,unsigned int length,
 int (*read)(void *,unsigned int,unsigned int *),
 int (*write)(void *,unsigned int,unsigned int),
 void (*stall)(void *,unsigned int),int (*progress)(void *),
 unsigned int *last,unsigned int *completed) {
 CONTEXT c;P13_FTS_RECOVERY_IO recovery;int result;
 if(!fw || !read || !write || !stall || !progress || !last || !completed)return P13_FTS_RECOVERY_ARGUMENT;
 c.Spi=(P13_SPI_PROBE_IO){read,write,stall,0};c.Progress=progress;
 c.LastCommand=0;c.Completed=0;
 c.Wire=(P13_FTS_RECOVERY_WIRE){&c,Exchange,Stall,Tx,Rx,sizeof(Tx)};
 recovery=(P13_FTS_RECOVERY_IO){&c,Read,Write,Stall};
 result=P13FtsRecover(&recovery,fw,length);*last=c.LastCommand;*completed=c.Completed;
 return result;
}
