/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_BULK_PIPE_H
#define P13001L_USB_BOARD_BULK_PIPE_H
#include "UsbBoardBulkRegs.h"
#include "../MusbHostControlLib/MusbBulkEventBridge.h"
#include "../MusbHostControlLib/MusbBulkTxPio.h"
#include "../MusbHostControlLib/MusbBulkRxPio.h"
typedef struct {
 P13_BOARD_BULK_REGS Board;P13_MUSB_ENDPOINT_EVENT Event;P13_BULK_TX_PIO Tx;P13_BULK_RX_PIO Rx;
 P13_BULK_EVENT_BRIDGE Bridge;P13_BULK_IO Raw,Io;BOOLEAN Open,Fault;
} P13_BOARD_BULK_PIPE;
/* Offline integration only. Caller supplies a real host owner and endpoint/FIFO
 * lease; it must also ensure independent source cutoff, clock, role, serialized
 * endpoint/index access and a legal execution level. No prerequisite is
 * established here. Do not use on tablet until the full owner is validated. */
EFI_STATUS P13BoardBulkPipeOpen(P13_BOARD_BULK_PIPE *,P13_BOARD_HOST_PIO *,VOID *,
 int (*)(VOID *,UINT8,int),UINT8,BOOLEAN);
int P13BoardBulkPipeHealthy(VOID *);
#endif
