/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_FIFO_PREP_H
#define P13001L_USB_BOARD_FIFO_PREP_H
#include <Uefi.h>
#include "UsbBoard.h"
typedef struct {
 USB_BOARD Board;VOID *Context;
 int (*DetachedOwnerValid)(VOID *);
 int (*QuiescentAndCapacityVerified)(VOID *,UINT32 Capacity);
 UINT32 Capacity;BOOLEAN Open,Configured,Fault;
} P13_BOARD_FIFO_PREP;
/* Before PHY host mode/start, the caller must have detached CDC, acquired
 * exclusive controller ownership, enabled clocks, stopped DMA, established
 * source safety and independently verified FIFO capacity. No prerequisite is
 * inferred from FDT alone. This isolated component supplies no power cutoff. */
EFI_STATUS P13BoardFifoPrepOpen(P13_BOARD_FIFO_PREP *,CONST VOID *Fdt,UINT32 FdtSize,
 VOID *Context,int (*DetachedOwnerValid)(VOID *),
 int (*QuiescentAndCapacityVerified)(VOID *,UINT32),UINT32 Capacity);
EFI_STATUS P13BoardFifoPrepKeyboard(P13_BOARD_FIFO_PREP *);
#endif
