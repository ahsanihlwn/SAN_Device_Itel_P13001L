/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_MUSB_START_H
#define P13001L_USB_BOARD_MUSB_START_H
#include <Uefi.h>
#include "UsbBoard.h"
#include "../MusbHostControlLib/MusbHostStart.h"
typedef struct {
 USB_BOARD Board;VOID *Context;
 int (*OwnerFifoPhyAndPowerValid)(VOID *);
 int (*PlatformEnable)(VOID *);int (*PlatformReset)(VOID *);
 VOID (*EmergencyOff)(VOID *);
 P13_MUSB_HOST_START Start;
 BOOLEAN Open,Fault;
} P13_BOARD_MUSB_START;
/* Isolated experimental backend. Owner callback must verify the real board's
 * detached/exclusive ownership, FIFO and PHY sequence, safe source and an
 * independently proven hardware cutoff; this module cannot establish them.
 * Caller retains state on any failure and owns controller teardown. */
EFI_STATUS P13BoardMusbStartOpen(P13_BOARD_MUSB_START *,CONST VOID *Fdt,UINT32 FdtSize,
 VOID *Context,int (*Guard)(VOID *),int (*Enable)(VOID *),int (*Reset)(VOID *),VOID (*EmergencyOff)(VOID *));
EFI_STATUS P13BoardMusbStartHost(P13_BOARD_MUSB_START *);
#endif
