/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_HOST_RX_H
#define P13001L_USB_BOARD_HOST_RX_H
#include "UsbBoardHostPio.h"
#include "../MusbHostControlLib/MusbHostInterruptIn.h"

typedef struct {
 P13_BOARD_HOST_PIO *Host;
 P13_RX_PACKET_IO Io;
 UINT8 Endpoint;
 BOOLEAN Ready,Fault,TokenPending;
} P13_BOARD_HOST_RX;
/* Attach only after the owner has reserved and configured the endpoint/FIFO,
 * programmed address/TT/toggle, and established exclusive serialized host
 * ownership. Guard must be cached and nonblocking at TPL_NOTIFY. No source,
 * endpoint configuration, DMA shutdown or ownership is implemented here. */
EFI_STATUS P13BoardHostRxOpen(P13_BOARD_HOST_RX *,P13_BOARD_HOST_PIO *,UINT8 endpoint);
int P13BoardHostRxHealthy(VOID *);
/* Stock PIO RX cleanup uses two FIFO flush writes. Pending endpoint IRQ or
 * uncertain CSR requires quarantine and owner-specific controller recovery. */
int P13BoardHostRxAbort(VOID *);
#endif
