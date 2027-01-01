/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechRecovery.h"
P13_FTS_RECOVERY_RESULT P13FtsRecover(const P13_FTS_RECOVERY_IO *io,
 const uint8_t *fw,size_t size) {
 P13_FTS_FW_PLAN plan;uint16_t ecc;uint32_t i,offset,length;
 uint8_t response[2],address[3],check[6];
 if(!io || !io->Read || !io->Write || !io->StallUs ||
    !P13FtsFwPlan(fw,size,&plan) || !P13FtsFwEcc(fw,plan.PramBytes,&ecc))
  return P13_FTS_RECOVERY_ARGUMENT;
 if(!io->Read(io->Context,0x90,response,2))return P13_FTS_RECOVERY_TRANSFER;
 if(response[0]!=0x82 || response[1]!=0xc5)return P13_FTS_RECOVERY_ID;
 if(!io->Read(io->Context,0xd0,response,1))return P13_FTS_RECOVERY_TRANSFER;
 if(response[0]!=1)return P13_FTS_RECOVERY_GATE;
 for(i=0;i<plan.ChunkCount;i++) {
  if(!P13FtsFwChunk(&plan,i,&offset,&length))return P13_FTS_RECOVERY_ARGUMENT;
  address[0]=(uint8_t)(offset>>16);address[1]=(uint8_t)(offset>>8);address[2]=(uint8_t)offset;
  if(!io->Write(io->Context,0xad,address,3) ||
     !io->Write(io->Context,0xae,fw+offset,length))return P13_FTS_RECOVERY_TRANSFER;
 }
 check[0]=check[1]=check[2]=0;
 check[3]=(uint8_t)(plan.PramBytes>>16);check[4]=(uint8_t)(plan.PramBytes>>8);
 check[5]=(uint8_t)plan.PramBytes;
 if(!io->Write(io->Context,0xcc,check,6))return P13_FTS_RECOVERY_TRANSFER;
 io->StallUs(io->Context,2000);
 for(i=0;i<100;i++) {
  if(!io->Read(io->Context,0xce,response,1))return P13_FTS_RECOVERY_TRANSFER;
  if(response[0]==0xa5)break;
  io->StallUs(io->Context,1000);
 }
 if(i==100)return P13_FTS_RECOVERY_ECC_TIMEOUT;
 if(!io->Read(io->Context,0xcd,response,2))return P13_FTS_RECOVERY_TRANSFER;
 if((((uint16_t)response[0]<<8)|response[1])!=ecc)return P13_FTS_RECOVERY_ECC_MISMATCH;
 if(!io->Write(io->Context,0x08,0,0))return P13_FTS_RECOVERY_TRANSFER;
 io->StallUs(io->Context,10000);
 return P13_FTS_RECOVERY_OK;
}
