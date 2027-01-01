/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_FIFO_GENERAL_H
#define P13001L_USB_BOARD_FIFO_GENERAL_H
#include "UsbBoardFifoPrep.h"
/* Experimental board FIFO profile: EP0 shared 64, EP1 TX/RX 512 each,
 * EP2 RX 64, EP3 RX 64. Requires 1216 verified bytes and full quiescence.
 * No proof of hardware FIFO capacity, safety, hub bandwidth or source power. */
EFI_STATUS P13BoardFifoPrepGeneral(P13_BOARD_FIFO_PREP *);
#endif
