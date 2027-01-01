/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_USERDATA_WINDOW_H
#define P13_USERDATA_WINDOW_H
#include "BootInfo.h"
#define P13_USERDATA_FIRST 2717696ULL
#define P13_USERDATA_LAST 62502903ULL
#define P13_USERDATA_BLOCKS (P13_USERDATA_LAST-P13_USERDATA_FIRST+1)
#define P13_PHYSICAL_BLOCKS 62507008ULL
int P13UserdataHeader(const MTK_U8 *Header,MTK_U64 At,MTK_U64 *ArrayLba);
int P13UserdataTables(const MTK_U8 *Primary,const MTK_U8 *Backup,
                      const MTK_U8 *PrimaryArray,const MTK_U8 *BackupArray);
int P13UserdataTranslate(MTK_U64 Lba,MTK_U64 Count,MTK_U64 *Physical);
#endif
