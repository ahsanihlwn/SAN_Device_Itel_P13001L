/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_AUDIT_SHA256_H
#define P13_AUDIT_SHA256_H
#include "BootInfo.h"
typedef struct { MTK_U32 State[8],Used;MTK_U64 Total;MTK_U8 Buffer[64]; } P13_SHA256;
void P13Sha256Init(P13_SHA256 *S);
void P13Sha256Update(P13_SHA256 *S,const MTK_U8 *Data,MTK_U32 Length);
void P13Sha256Final(P13_SHA256 *S,MTK_U8 Digest[32]);
#endif
