/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_ROOT_RESET_H
#define P13001L_USB_BOARD_ROOT_RESET_H
#include "UsbBoardHostPio.h"
#include "../UsbDescriptorLib/UsbBootEnumerate.h"

typedef struct {
 P13_BOARD_HOST_PIO *Host;
 VOID *Context;
 UINT64 (*NowMs)(VOID *);
 int (*ServiceAndWait)(VOID *);
 /* 1: connection event currently valid; 0: disconnected; other: unknown. */
 int (*Attached)(VOID *);
 /* 1 only with all DMA, other endpoints and CDC quiescent. */
 int (*Quiescent)(VOID *);
 BOOLEAN Fault;
} P13_BOARD_ROOT_RESET;
/* Stock-derived port reset. Caller must hold host ownership, validate power,
 * maintain connection-event state, and own recovery of every changed PHY,
 * FIFO, DMA and controller register. These callbacks do not provide a
 * fail-safe source shutoff or a full host lifecycle. No native test yet. */
int P13BoardRootReset(VOID *,P13_ENUM_SPEED *);
#endif
