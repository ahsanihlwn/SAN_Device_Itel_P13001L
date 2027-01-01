/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_RAM_MEDIA_H
#define P13_RAM_MEDIA_H
#include "BootInfo.h"
#define P13_RAM_MEDIA_TABLE_BYTES 92
int P13BuildRamMediaTable(const MTK_U8 *Image,MTK_U64 Bytes,MTK_U64 Base,
                         MTK_U32 ImageCrc,MTK_U8 Table[P13_RAM_MEDIA_TABLE_BYTES]);
int P13UpperCandidate(MTK_U64 Start,MTK_U64 Pages,MTK_U64 Bytes,MTK_U64 *Base);
#endif
