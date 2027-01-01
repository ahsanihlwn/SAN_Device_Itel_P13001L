/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_KEYBOARD_H
#define P13001L_USB_BOARD_KEYBOARD_H
#include "UsbBoardHostRxTarget.h"
#include "../UsbDescriptorLib/UsbKeyboardSession.h"
typedef struct {
 P13_BOARD_HOST_RX Rx;
 P13_USB_KEYBOARD_SESSION Session;
 BOOLEAN Started,Fault,ConsoleMarker,ConsoleConnected;
} P13_BOARD_KEYBOARD;
/* Direct-root boot keyboard only. Caller owns the already-established and
 * independently guarded host/source, reserved RX FIFO, data toggle, scheduler,
 * cleanup, and ExitBootServices handoff. No hub,
 * host startup, source control or EFI USB2 HCD is implemented here. */
EFI_STATUS P13BoardKeyboardStart(P13_BOARD_KEYBOARD *,P13_BOARD_HOST_PIO *,
                                 CONST P13_KEYBOARD_ROUTE *,UINT8 hw_ep,UINT64 now_ms);
/* Experimental one-tier hub route. hub_verified must mean descriptor, port,
 * power budget and (for split traffic) single-TT mode were validated by an
 * owned enumeration path. This function cannot prove that assertion. */
EFI_STATUS P13BoardKeyboardStartHub(P13_BOARD_KEYBOARD *,P13_BOARD_HOST_PIO *,
                                    CONST P13_KEYBOARD_ROUTE *,UINT8,UINT64,int hub_verified);
EFI_STATUS P13BoardKeyboardTick(P13_BOARD_KEYBOARD *,UINT64 now_ms);
/* EDK II ConsoleSplitter integration. Does not update the ConIn variable.
 * Call only at TPL_APPLICATION; the handle belongs exclusively to this
 * keyboard session. A failure may leave state quarantined for recovery. */
EFI_STATUS P13BoardKeyboardConnectConsole(P13_BOARD_KEYBOARD *);
EFI_STATUS P13BoardKeyboardDisconnectConsole(P13_BOARD_KEYBOARD *);
EFI_STATUS P13BoardKeyboardStop(P13_BOARD_KEYBOARD *);
#endif
