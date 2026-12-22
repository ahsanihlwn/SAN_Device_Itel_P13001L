/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkSpiLongTransfer.h"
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
#define CMD_PAUSED 0x33010u

static int Clean(const MTK_SPI_PROBE_IO *io) {
 int ok=1;
 if(!io->Write(io->Context,CMD,0))ok=0;
 if(!io->Write(io->Context,CMD,4))ok=0;
 if(!io->Write(io->Context,CMD,0))ok=0;
 if(!io->Write(io->Context,CFG0,0))ok=0;
 if(!io->Write(io->Context,CFG1,0))ok=0;
 if(!io->Write(io->Context,CFG2,0))ok=0;
 if(!io->Write(io->Context,PAD,0))ok=0;
 return ok;
}

MTK_SPI_PROBE_RESULT MtkSpiLongTransfer(const MTK_SPI_PROBE_IO *io,
 const uint8_t *tx,uint8_t *rx,uint32_t len,MTK_SPI_PROGRESS progress) {
 static const uint32_t check[]={CFG0,CFG1,CMD,PAD,CFG2};
 uint32_t v,status,word,i,j,off=0,n,poll;
 MTK_SPI_PROBE_RESULT result=MTK_SPI_PROBE_OK;
 if(!io || !io->Read || !io->Write || !io->Stall || !tx || !progress ||
    !len || len>MTK_SPI_LONG_MAX_BYTES)return MTK_SPI_PROBE_BAD_ARGUMENT;
 for(i=0;i<sizeof(check)/sizeof(check[0]);++i) {
  if(!io->Read(io->Context,check[i],&v))return MTK_SPI_PROBE_IO_ERROR;
  if(v)return MTK_SPI_PROBE_BUSY;
 }
 if(!io->Read(io->Context,STATUS1,&v))return MTK_SPI_PROBE_IO_ERROR;
 if(v!=1)return MTK_SPI_PROBE_BUSY;
 if(!io->Read(io->Context,STATUS0,&status))return MTK_SPI_PROBE_IO_ERROR;
 if(status)return MTK_SPI_PROBE_BUSY;
 if(!progress(io->Context) || !io->Write(io->Context,CFG0,0x002f002f) ||
    !io->Write(io->Context,CFG2,0x00170017) ||
    !io->Write(io->Context,PAD,0) || !io->Write(io->Context,CMD,CMD_PAUSED)) {
  result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;
 }
 while(off<len) {
  n=len-off<32u?len-off:32u;
  if(!progress(io->Context) || !io->Write(io->Context,CFG1,((n-1u)<<16)|0x2fu)) {
   result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;
  }
  for(i=0;i<(n+3u)/4u;++i) {
   word=0;
   for(j=0;j<4u && i*4u+j<n;++j)word|=(uint32_t)tx[off+i*4u+j]<<(8u*j);
   if(!io->Write(io->Context,TXDATA,word)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
  }
  if(!io->Write(io->Context,CMD,CMD_PAUSED|(off==0?1u:2u))) {
   result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;
  }
  for(poll=0;poll<1000u;++poll) {
   if(!progress(io->Context) || !io->Read(io->Context,STATUS1,&v)) {
    result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;
   }
   if(v==1u) {
    if(!io->Read(io->Context,STATUS0,&status)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
    if(status&1u) {result=MTK_SPI_PROBE_UNEXPECTED_STATUS;goto cleanup;}
    if(status&2u)break;
   }
   io->Stall(io->Context,50);
  }
  if(poll==1000u) {result=MTK_SPI_PROBE_TIMEOUT;goto cleanup;}
  for(i=0;i<(n+3u)/4u;++i) {
   if(!io->Read(io->Context,RXDATA,&word)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
   if(rx)for(j=0;j<4u && i*4u+j<n;++j)rx[off+i*4u+j]=(uint8_t)(word>>(j*8u));
  }
  off+=n;
 }
cleanup:
 if(!Clean(io))return MTK_SPI_PROBE_CLEANUP_ERROR;
 return result;
}
