/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_HOST_FIFO_H
#define P13001L_USB_BOARD_HOST_FIFO_H
#include "UsbBoardHostPio.h"
typedef struct {
 P13_BOARD_HOST_PIO *Host;VOID *Context;
 /* Must independently verify exclusive controller ownership, idle EP0/RX1,
  * stopped DMA, and a verified FIFO capacity of at least Capacity bytes. */
 int (*QuiescentAndCapacityVerified)(VOID *,UINT32 Capacity);
 UINT32 Capacity;BOOLEAN Configured,Fault;
} P13_BOARD_HOST_FIFO;
/* Offline candidate. Does not discover FIFO capacity or stop a live device.
 * An uncertain write quarantines the object and requires owner shutdown/reset. */
EFI_STATUS P13BoardHostPrepareKeyboardFifo(P13_BOARD_HOST_FIFO *);
#endif
