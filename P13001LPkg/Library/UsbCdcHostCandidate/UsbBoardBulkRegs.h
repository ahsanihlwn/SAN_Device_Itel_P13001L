/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_BULK_REGS_H
#define P13001L_USB_BOARD_BULK_REGS_H
#include "UsbBoardHostPio.h"
#include "../MusbHostControlLib/MusbRxToggle.h"
typedef struct {
 P13_BOARD_HOST_PIO *Host;VOID *Context;int (*EndpointAndFifoValid)(VOID *,UINT8,int);
 P13_MUSB_REG_IO Registers;P13_TOGGLE_IO Toggle;UINT8 Endpoint;BOOLEAN Input,Open,Fault;
} P13_BOARD_BULK_REGS;
/* Unlinked board adapter. Call only after the owner has physically qualified
 * host role, exclusive control, clocks, bounded FIFO, source protection and
 * endpoint/IRQ serialization. This adapter does not establish those facts. */
EFI_STATUS P13BoardBulkRegsOpen(P13_BOARD_BULK_REGS *,P13_BOARD_HOST_PIO *,VOID *,int (*)(VOID *,UINT8,int),UINT8,BOOLEAN);
int P13BoardBulkRegsHealthy(VOID *);
#endif
