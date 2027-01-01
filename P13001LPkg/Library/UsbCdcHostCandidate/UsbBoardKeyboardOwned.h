/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_KEYBOARD_OWNED_H
#define P13001L_USB_BOARD_KEYBOARD_OWNED_H
#include "UsbBoardKeyboard.h"
#include "UsbBoardRootEnumerate.h"
#include "UsbBoardHubEnumerate.h"
#include "../UsbRoleOwnershipLib/UsbHostHandoffWait.h"
typedef struct {
 P13_BOARD_HOST_PIO Pio;P13_BOARD_ROOT_ENUM Enumerator;P13_BOARD_HUB_ENUM HubEnumerator;P13_BOARD_KEYBOARD Keyboard;
 P13_KEYBOARD_ROUTE Route;P13_HANDOFF_WAIT *Owner;
 BOOLEAN Active,Fault;
} P13_BOARD_KEYBOARD_OWNED;
typedef struct {
 CONST VOID *Fdt;UINT32 FdtSize;VOID *Context;
 int (*OwnerAndPowerValid)(VOID *);UINT64 (*NowMs)(VOID *);
 int (*ServiceAndWait)(VOID *);int (*ResetRoot)(VOID *,P13_ENUM_SPEED *);
 /* Mandatory: verify host owner already configured bounded FIFOs. */
 int (*VerifyFifoReady)(VOID *);
 UINT8 RxEndpoint,HubMaxPorts;BOOLEAN HubPowerBudgetVerified;
} P13_BOARD_KEYBOARD_OWNED_CONFIG;
/* Attach only after the asynchronous owner is ACTIVE and the caller has
 * verified FIFO preparation by the host owner. Start/Stop run at TPL_APPLICATION. Tick may
 * run at TPL_CALLBACK; after an error caller must immediately schedule Stop
 * at TPL_APPLICATION, with an independently proven hardware cutoff already
 * protecting the source. This module supplies no physical source guard. */
EFI_STATUS P13BoardKeyboardOwnedStart(P13_BOARD_KEYBOARD_OWNED *,P13_HANDOFF_WAIT *,CONST P13_BOARD_KEYBOARD_OWNED_CONFIG *);
EFI_STATUS P13BoardKeyboardOwnedTick(P13_BOARD_KEYBOARD_OWNED *,UINT64);
EFI_STATUS P13BoardKeyboardOwnedStop(P13_BOARD_KEYBOARD_OWNED *);
#endif
