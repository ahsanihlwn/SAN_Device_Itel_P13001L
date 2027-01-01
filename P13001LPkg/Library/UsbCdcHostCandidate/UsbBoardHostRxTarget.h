/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_HOST_RX_TARGET_H
#define P13001L_USB_BOARD_HOST_RX_TARGET_H
#include "UsbBoardHostRx.h"
#include "../MusbHostControlLib/MusbRxTargetApply.h"
/* Program one reserved, idle RX endpoint. The owner must first configure a
 * suitable FIFO, validated hub/TT route, data toggle and exclusive access. */
P13_TARGET_RESULT P13BoardHostRxTarget(P13_BOARD_HOST_RX *,UINT8 address,
                                       UINT16 hub_port,CONST P13_MUSB_INTERRUPT_TARGET *);
#endif
