/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_MUSB_STOP_H
#define P13001L_USB_BOARD_MUSB_STOP_H
#include <Uefi.h>
#include "UsbBoard.h"
#include "../MusbHostControlLib/MusbHostStop.h"
typedef struct {
 USB_BOARD Board;VOID *Context;
 int (*ExclusiveAndQuiescent)(VOID *);
 int (*LeaveHostPhy)(VOID *);int (*FlushDma)(VOID *);int (*PlatformDisable)(VOID *);
 VOID (*EmergencyOff)(VOID *);
 P13_MUSB_HOST_STOP Stop;
 BOOLEAN Open,Fault;
} P13_BOARD_MUSB_STOP;
/* This adapter requires exclusive controller ownership and no outstanding
 * endpoint requests even after source failure. Platform callback semantics,
 * independent power cutoff, and safe restoration must be established by the
 * board owner. All operations execute at TPL_APPLICATION. */
EFI_STATUS P13BoardMusbStopOpen(P13_BOARD_MUSB_STOP *,CONST VOID *Fdt,UINT32 FdtSize,
 VOID *Context,int (*ExclusiveAndQuiescent)(VOID *),int (*LeaveHostPhy)(VOID *),
 int (*FlushDma)(VOID *),int (*PlatformDisable)(VOID *),VOID (*EmergencyOff)(VOID *));
EFI_STATUS P13BoardMusbStopHost(P13_BOARD_MUSB_STOP *);
#endif
