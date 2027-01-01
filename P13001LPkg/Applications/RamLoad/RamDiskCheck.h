/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_RAM_DISK_CHECK_H
#define P13_RAM_DISK_CHECK_H
#include "BootInfo.h"
/* 1: legacy 512-byte FAT volume; 2: checked GPT with one EFI FAT partition. */
int P13RamDiskCheck(const MTK_U8 *Image,MTK_U64 Size);
#endif
