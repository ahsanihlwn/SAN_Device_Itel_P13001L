/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_KEYBOARD_HOST_H
#define P13001L_USB_BOARD_KEYBOARD_HOST_H
#include "UsbBoardKeyboard.h"
#include "UsbBoardRootEnumerate.h"
#include "../UsbRoleOwnershipLib/UsbHostLifecycle.h"

typedef struct {
 P13_HOST_LIFECYCLE Lifecycle;
 P13_BOARD_HOST_PIO Pio;
 P13_BOARD_ROOT_ENUM Enumerator;
 P13_BOARD_KEYBOARD Keyboard;
 P13_KEYBOARD_ROUTE Route;
 BOOLEAN Active,Fault;
} P13_BOARD_KEYBOARD_HOST;
typedef struct {
 P13_HOST_LIFECYCLE_IO Lifecycle;
 CONST VOID *Fdt;
 UINT32 FdtSize;
 VOID *Context;
 int (*OwnerAndPowerValid)(VOID *);
 UINT64 (*NowMs)(VOID *);
 int (*ServiceAndWait)(VOID *);
 int (*ResetRoot)(VOID *,P13_ENUM_SPEED *);
 UINT8 RxEndpoint;
} P13_BOARD_KEYBOARD_HOST_CONFIG;

/* Experimental composition only. The physical lifecycle callbacks, source
 * fail-safe, root reset, endpoint FIFO configuration, scheduler and EBS
 * shutdown are the caller's responsibility and are not supplied here.
 * Start and Stop require TPL_APPLICATION. Tick must be serialized with them.
 * Keep the entire object allocated on a failed or quarantined teardown. */
EFI_STATUS P13BoardKeyboardHostStart(P13_BOARD_KEYBOARD_HOST *,CONST P13_BOARD_KEYBOARD_HOST_CONFIG *);
EFI_STATUS P13BoardKeyboardHostTick(P13_BOARD_KEYBOARD_HOST *,UINT64 now_ms);
EFI_STATUS P13BoardKeyboardHostStop(P13_BOARD_KEYBOARD_HOST *);
#endif
