/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkSpiFrameProbe.h"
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
MTK_SPI_PROBE_RESULT MtkSpiProbeFrame(const MTK_SPI_PROBE_IO *io,uint8_t rx[MTK_SPI_FRAME_BYTES]) {
 static const uint32_t check[]={CFG0,CFG1,CMD,PAD,CFG2};
 uint8_t tmp[MTK_SPI_FRAME_BYTES];uint32_t v,status,word,i,j,k,off=0,n,poll;
 MTK_SPI_PROBE_RESULT result=MTK_SPI_PROBE_OK;
 if(!io || !io->Read || !io->Write || !io->Stall || !rx)return MTK_SPI_PROBE_BAD_ARGUMENT;
 for(i=0;i<sizeof(check)/sizeof(check[0]);++i) {
  if(!io->Read(io->Context,check[i],&v))return MTK_SPI_PROBE_IO_ERROR;
  if(v)return MTK_SPI_PROBE_BUSY;
 }
 if(!io->Read(io->Context,STATUS1,&v))return MTK_SPI_PROBE_IO_ERROR;
 if(v!=1)return MTK_SPI_PROBE_BUSY;
 if(!io->Read(io->Context,STATUS0,&status))return MTK_SPI_PROBE_IO_ERROR;
 if(status)return MTK_SPI_PROBE_BUSY;
 if(!io->Write(io->Context,CFG0,0x002f002f) ||
    !io->Write(io->Context,CFG2,0x00170017) ||
    !io->Write(io->Context,PAD,0) || !io->Write(io->Context,CMD,CMD_PAUSED)) {
  result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;
 }
 for(k=0;k<3;++k) {
  n=k<2?32u:29u;
  if(!io->Write(io->Context,CFG1,((n-1u)<<16)|0x2fu)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
  for(i=0;i<(n+3u)/4u;++i) {
   /* command 01 A0 00 54 followed by zero bytes */
   word=(k==0 && i==0)?0x5400a001u:0;
   if(!io->Write(io->Context,TXDATA,word)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
  }
  if(!io->Write(io->Context,CMD,CMD_PAUSED|(k==0?1u:2u))) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
  for(poll=0;poll<1000u;++poll) {
   if(!io->Read(io->Context,STATUS1,&v)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
   if(v==1u) {
    if(!io->Read(io->Context,STATUS0,&status)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
    if(status&1u) {result=MTK_SPI_PROBE_UNEXPECTED_STATUS;goto cleanup;}
    if(status&2u) break;
   }
   io->Stall(io->Context,50);
  }
  if(poll==1000u) {result=MTK_SPI_PROBE_TIMEOUT;goto cleanup;}
  for(i=0;i<(n+3u)/4u;++i) {
   if(!io->Read(io->Context,RXDATA,&word)) {result=MTK_SPI_PROBE_IO_ERROR;goto cleanup;}
   for(j=0;j<4u && i*4u+j<n;++j)tmp[off+i*4u+j]=(uint8_t)(word>>(j*8u));
  }
  off+=n;
 }
cleanup:
 if(!Clean(io))return MTK_SPI_PROBE_CLEANUP_ERROR;
 if(result==MTK_SPI_PROBE_OK)for(i=0;i<MTK_SPI_FRAME_BYTES;++i)rx[i]=tmp[i];
 return result;
}
