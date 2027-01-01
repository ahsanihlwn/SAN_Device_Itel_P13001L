/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_DMA_FLUSH_H
#define P13001L_USB_BOARD_DMA_FLUSH_H
#include <Uefi.h>
#include "UsbBoard.h"
typedef struct {
 USB_BOARD Board;VOID *Context;
 int (*ExclusiveAndQuiescent)(VOID *);int (*QmuStopped)(VOID *);
 BOOLEAN Open,Flushed,Fault;
} P13_BOARD_DMA_FLUSH;
/* Only after PIO endpoints have been stopped, controller/clock ownership is
 * exclusive and the board has independently proved QMU is stopped. The
 * stock-derived channel clear does not stop QMU and does not prove source
 * power is off. Caller retains this object after any fault. */
EFI_STATUS P13BoardDmaFlushOpen(P13_BOARD_DMA_FLUSH *,CONST VOID *Fdt,UINT32 FdtSize,
 VOID *Context,int (*ExclusiveAndQuiescent)(VOID *),int (*QmuStopped)(VOID *));
int P13BoardDmaFlushRun(VOID *Context);
#endif
