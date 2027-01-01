/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_PLATFORM_RESET_H
#define P13001L_USB_BOARD_PLATFORM_RESET_H
#include <Uefi.h>
#include "UsbBoard.h"
typedef struct {
 USB_BOARD Board;VOID *Context;int (*ExclusiveAndQuiescent)(VOID *);
 BOOLEAN Open,Fault;
} P13_BOARD_PLATFORM_RESET;
/* Use only after board/clock, exclusive owner, idle endpoints/DMA and source
 * safety are independently established. This does not prove any of them. */
EFI_STATUS P13BoardPlatformResetOpen(P13_BOARD_PLATFORM_RESET *,CONST VOID *Fdt,UINT32 FdtSize,
 VOID *Context,int (*ExclusiveAndQuiescent)(VOID *));
int P13BoardPlatformResetRun(VOID *Context);
#endif
