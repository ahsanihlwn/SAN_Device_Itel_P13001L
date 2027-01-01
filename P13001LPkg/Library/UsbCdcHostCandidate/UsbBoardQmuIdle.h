/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_QMU_IDLE_H
#define P13001L_USB_BOARD_QMU_IDLE_H
#include <Uefi.h>
#include "UsbBoard.h"
typedef struct {
 USB_BOARD Board; VOID *Context; int (*ExclusiveAndQuiescent)(VOID *);
 BOOLEAN Open, Fault;
} P13_BOARD_QMU_IDLE;
/* Read-only, unlinked diagnostic. Admits the compiled board and requires an
 * independently established clock and exclusive controller lease. A zero
 * successful result is never proof of VBUS-off. No native coverage has been established. */
EFI_STATUS P13BoardQmuIdleOpen(P13_BOARD_QMU_IDLE *, CONST VOID *, UINT32,
 VOID *, int (*ExclusiveAndQuiescent)(VOID *));
int P13BoardQmuIdleCheck(VOID *);
#endif
