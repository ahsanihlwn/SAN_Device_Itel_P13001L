/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_NATIVE_SCANOUT_H
#define P13001L_NATIVE_SCANOUT_H
#include "BootInfo.h"
typedef MTK_U32 (*P13001L_SCAN_READ)(MTK_U64 Address,void *Context);
typedef void (*P13001L_SCAN_WRITE)(MTK_U64 Address,MTK_U32 Value,void *Context);
int MtkOpaqueScanout(const MTK_BOOT_INFO *Info,P13001L_SCAN_READ Read,
                     P13001L_SCAN_WRITE Write,void *Context);
#endif
