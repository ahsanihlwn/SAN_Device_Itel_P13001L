/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_BULK_TRANSFER_H
#define P13001L_USB_BOARD_BULK_TRANSFER_H
#include "UsbBoardBulkTarget.h"
#include "../MusbHostControlLib/MusbBulkRunner.h"
typedef struct {P13_USB_SPEED Speed;UINT8 DeviceEp,Address,Parent,Translator,Port;
 UINT16 MaxPacket;int RootHigh,MultiTt;UINT64 TimeoutMs;UINT32 MaxSteps;} P13_BOARD_BULK_REQUEST;
typedef enum {P13_BOARD_BULK_OK,P13_BOARD_BULK_INVALID,P13_BOARD_BULK_TARGET_REJECT,
 P13_BOARD_BULK_UNCERTAIN,P13_BOARD_BULK_IO_FAILED} P13_BOARD_BULK_RESULT;
/* Experimental nonpublished bridge toward EFI_USB2_HC_PROTOCOL. Caller owns
 * topology, source fail-safe, clock, FIFO, serialization, execution level and
 * callback/buffer lifetime. A timeout or failure is not proof of VBUS off. */
P13_BOARD_BULK_RESULT P13BoardBulkTransfer(P13_BOARD_BULK_PIPE *,CONST P13_BOARD_BULK_REQUEST *,
 const P13_BULK_RUNNER_IO *,UINT8 *buffer,UINTN *length,UINT8 *toggle,P13_BULK_STATE *detail);
#endif
