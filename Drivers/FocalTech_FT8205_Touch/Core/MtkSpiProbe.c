/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkSpiProbe.h"
#include <stddef.h>
#define CFG0 0x00u
#define CFG1 0x04u
#define TXDATA 0x10u
#define RXDATA 0x14u
#define CMD 0x18u
#define STATUS0 0x1cu
#define STATUS1 0x20u
#define PAD 0x24u
#define CFG2 0x28u
#define PAUSE 0x10u
#define RESET 0x04u
#define ACTIVATE 0x01u
#define FINISH_PAUSE_IE 0x30000u
#define TXRX_MSB 0x3000u
static int Clean(const MTK_SPI_PROBE_IO *io) {
 int ok=1;
 /* Probe only accepts a zero initial configuration. Reset is controller-local;
  * cleanup success here means writes succeeded, not proven hardware quiescence. */
 if(!io->Write(io->Context,CMD,0)) ok=0;
 if(!io->Write(io->Context,CMD,RESET)) ok=0;
 if(!io->Write(io->Context,CMD,0)) ok=0;
 if(!io->Write(io->Context,CFG0,0)) ok=0;
 if(!io->Write(io->Context,CFG1,0)) ok=0;
 if(!io->Write(io->Context,CFG2,0)) ok=0;
 if(!io->Write(io->Context,PAD,0)) ok=0;
 return ok;
}
MTK_SPI_PROBE_RESULT MtkSpiProbeFirmware(const MTK_SPI_PROBE_IO *io,uint8_t rx[10]) {
 static const uint32_t check[]={CFG0,CFG1,CMD,PAD,CFG2};
 static const uint32_t offsets[]={CFG0,CFG1,CFG2,PAD,CMD,TXDATA,TXDATA,TXDATA,CMD};
 /* 4 MHz at nominal 192 MHz: SCK half-period 24, default CS period 48.
  * FTS firmware version register read: A6 A0 00 01, then six zero bytes. */
 static const uint32_t values[]={0x002f002fu,0x0009002fu,0x00170017u,0,
     TXRX_MSB|FINISH_PAUSE_IE|PAUSE,0x0100a0a6u,0,0,
     TXRX_MSB|FINISH_PAUSE_IE|PAUSE|ACTIVATE};
 uint32_t v,status,word,i,j;uint8_t tmp[12];MTK_SPI_PROBE_RESULT result=MTK_SPI_PROBE_OK;
 if(!io || !io->Read || !io->Write || !io->Stall || !rx) return MTK_SPI_PROBE_BAD_ARGUMENT;
 for(i=0;i<sizeof(check)/sizeof(check[0]);++i) {
  if(!io->Read(io->Context,check[i],&v)) return MTK_SPI_PROBE_IO_ERROR;
  if(v!=0) return MTK_SPI_PROBE_BUSY;
 }
 /* Experimental idle interpretation: stock code waits for STATUS1 nonzero;
  * a related SoC documents bit zero as idle, not busy. STATUS0 may clear on
  * read. Refuse stale completion rather than attributing it to this transfer. */
 if(!io->Read(io->Context,STATUS1,&v)) return MTK_SPI_PROBE_IO_ERROR;
 if(v!=1u) return MTK_SPI_PROBE_BUSY;
 if(!io->Read(io->Context,STATUS0,&status)) return MTK_SPI_PROBE_IO_ERROR;
 if(status!=0) return MTK_SPI_PROBE_BUSY;
 for(i=0;i<sizeof(offsets)/sizeof(offsets[0]);++i) {
  if(!io->Write(io->Context,offsets[i],values[i])) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
 }
 for(i=0;i<1000u;++i) {
  if(!io->Read(io->Context,STATUS1,&v)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
  if(v==1u) {
   if(!io->Read(io->Context,STATUS0,&status)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
   if(status&1u) {result=MTK_SPI_PROBE_UNEXPECTED_STATUS;goto cleanup;}
   if(status&2u) break;
  }
  io->Stall(io->Context,50);
 }
 if(i==1000u) {result=MTK_SPI_PROBE_TIMEOUT;goto cleanup;}
 for(i=0;i<3;++i) {
  if(!io->Read(io->Context,RXDATA,&word)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
  for(j=0;j<4;++j) tmp[i*4+j]=(uint8_t)(word>>(8*j));
 }
cleanup:
 if(!Clean(io)) return MTK_SPI_PROBE_CLEANUP_ERROR;
 if(result==MTK_SPI_PROBE_OK) for(i=0;i<10;++i) rx[i]=tmp[i];
 return result;
}
