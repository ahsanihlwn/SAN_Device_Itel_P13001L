/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "RamWire.h"
STATIC UINT32 U32(CONST UINT8 *P) {return P[0]|((UINT32)P[1]<<8)|((UINT32)P[2]<<16)|((UINT32)P[3]<<24);}
BOOLEAN RamDecode(CONST UINT8 B[32],UINT32 Expected,RAM_FRAME *F) {
  STATIC CONST UINT8 Magic[8]={'P','1','3','R','A','M','1',0};UINTN I;
  if (!B || !F) return FALSE;
  for (I=0; I<8; ++I) if (B[I]!=Magic[I]) return FALSE;
  F->Type=U32(B+8);F->Sequence=U32(B+12);F->Offset=U32(B+16)|((UINT64)U32(B+20)<<32);
  F->Length=U32(B+24);F->Crc=U32(B+28);
  return F->Sequence==Expected && F->Type>=1 && F->Type<=5;
}
BOOLEAN RamDataRange(CONST RAM_FRAME *F,UINT64 Position,UINT64 Size) {
  return F!=NULL && (F->Type==2 || F->Type==3) && F->Offset==Position && F->Length>0 &&
    Size<=RAM_MAX_IMAGE && Position<=Size && F->Length<=Size-Position &&
    (F->Type==3 || F->Length<=RAM_MAX_CHUNK);
}
