/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_BULK_TARGET_H
#define P13001L_USB_BOARD_BULK_TARGET_H
#include "UsbBoardBulkPipe.h"
#include "../MusbHostControlLib/MusbBulkTargetApply.h"
/* Only a serialized idle pipe with an established owner/FIFO and verified
 * hub/TT topology may be retargeted. Does not enable source or prove safety. */
P13_TARGET_RESULT P13BoardBulkPipeTarget(P13_BOARD_BULK_PIPE *,P13_USB_SPEED,UINT8 device_ep,
 UINT8 address,UINT16 packet,int root_hs,UINT8 parent,UINT8 tt,UINT8 port,int multi_tt);
#endif
