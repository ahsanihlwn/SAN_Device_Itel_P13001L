/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechFw.h"
int P13FtsFwPlan(const uint8_t *fw,size_t n,P13_FTS_FW_PLAN *out) {
 uint32_t words,inv,bytes;P13_FTS_FW_PLAN p;
 if(!fw || !out || n<0x120u || n>P13_FTS_FW_MAX_BYTES)return 0;
 words=((uint32_t)fw[0x100]<<8)|fw[0x101];
 inv=((uint32_t)fw[0x102]<<8)|fw[0x103];
 if(words+inv!=0xffffu)return 0;
 bytes=words*2u;
 if(bytes<0x120u || bytes>n || bytes>P13_FTS_FW_MAX_BYTES)return 0;
 p.PramBytes=bytes;p.ChunkCount=(bytes+P13_FTS_FW_CHUNK_BYTES-1u)/P13_FTS_FW_CHUNK_BYTES;
 *out=p;return 1;
}
int P13FtsFwChunk(const P13_FTS_FW_PLAN *p,uint32_t i,uint32_t *offset,uint32_t *length) {
 uint32_t off,left;
 if(!p || !offset || !length || offset==length || p->PramBytes<0x120u ||
    p->PramBytes>P13_FTS_FW_MAX_BYTES || (p->PramBytes&1u) ||
    p->ChunkCount!=(p->PramBytes+P13_FTS_FW_CHUNK_BYTES-1u)/P13_FTS_FW_CHUNK_BYTES ||
    i>=p->ChunkCount)return 0;
 off=i*P13_FTS_FW_CHUNK_BYTES;left=p->PramBytes-off;
 *offset=off;*length=left<P13_FTS_FW_CHUNK_BYTES?left:P13_FTS_FW_CHUNK_BYTES;return 1;
}
int P13FtsBuildWrite(uint8_t command,const uint8_t *data,uint32_t n,
                     uint8_t *tx,size_t cap,size_t *written) {
 size_t i,total=(size_t)n+10u;
 if(!tx || !written || (n && !data) || n>P13_FTS_FW_CHUNK_BYTES || cap<total)return 0;
 for(i=0;i<total;++i)tx[i]=0;
 tx[0]=command;tx[2]=(uint8_t)(n>>8);tx[3]=(uint8_t)n;
 for(i=0;i<n;++i)tx[7+i]=data[i];
 *written=total;return 1;
}
int P13FtsFwEcc(const uint8_t *data,size_t n,uint16_t *out) {
 uint16_t crc=0;size_t i;unsigned bit;
 if(!data || !out || !n || (n&1u) || n>P13_FTS_FW_MAX_BYTES)return 0;
 for(i=0;i<n;i+=2) {
  crc^=(uint16_t)(((uint16_t)data[i]<<8)|data[i+1]);
  for(bit=0;bit<16;bit++)crc=(uint16_t)((crc>>1)^((crc&1u)?0x8408u:0));
 }
 *out=crc;return 1;
}
