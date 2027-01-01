/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_SANI_USB_KEYBOARD_SERVICE_H
#define P13001L_SANI_USB_KEYBOARD_SERVICE_H
#include <Uefi.h>
#include "UsbBoardKeyboardOwned.h"
#include "../../../../SanI/SanIFirmwarePkg/Library/InputServiceWait/SanIInputService.h"
typedef struct {
 P13_HANDOFF_WAIT *Owner;P13_BOARD_KEYBOARD_OWNED Keyboard;
 P13_BOARD_KEYBOARD_OWNED_CONFIG KeyboardConfig;
 SAN_I_INPUT_SERVICE_PROTOCOL Protocol;
 EFI_HANDLE Handle;EFI_EVENT Event,ExitEvent;
 UINT64 (*NowMs)(VOID *);VOID *ClockContext;
 BOOLEAN Installed,Started,Fault,Exited;
} P13_SANI_USB_SERVICE;
/* Experimental provider; application-level Start/Service/Stop only. An
 * independently proven crash-safe hardware source cutoff and valid board
 * callbacks are mandatory and are not provided here. The provider object and
 * all callbacks must remain resident until it is stopped or boot services end.
 * On any failed start/stop keep the object resident while any event or
 * protocol remains open or the owner is quarantined.
 * This is not a general EFI USB host controller or an OS driver. */
EFI_STATUS P13SaniUsbServiceStart(P13_SANI_USB_SERVICE *,P13_HANDOFF_WAIT *,
 CONST P13_BOARD_KEYBOARD_OWNED_CONFIG *,UINT64 (*NowMs)(VOID *),VOID *ClockContext);
EFI_STATUS P13SaniUsbServiceStop(P13_SANI_USB_SERVICE *);
#endif
