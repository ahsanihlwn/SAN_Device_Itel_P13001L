/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_ROOT_ENUMERATE_H
#define P13001L_USB_BOARD_ROOT_ENUMERATE_H
#include "UsbBoardHostPio.h"
#include "../MusbHostControlLib/MusbAsyncControl.h"
#include "../UsbDescriptorLib/UsbKeyboardRoute.h"

typedef struct {
 P13_BOARD_HOST_PIO *Host;
 VOID *Context;
 UINT64 (*NowMs)(VOID *);
 /* Service the source and ownership guard, then wait up to one millisecond. */
 int (*ServiceAndWait)(VOID *);
 int (*ResetRoot)(VOID *,P13_ENUM_SPEED *);
 P13_ASYNC_CONTROL Transfer;
 P13_ENUM_SPEED Speed;
 UINT8 Packet;
 UINT8 Buffer[1024];
 BOOLEAN Fault,Quarantined;
} P13_BOARD_ROOT_ENUM;

/* Internal bounded EP0 helpers, shared by the experimental hub adapter. */
int P13BoardEnumHealthy(P13_BOARD_ROOT_ENUM *);
int P13BoardEnumControl(void *,const uint8_t setup[8],uint8_t *,uint16_t,uint16_t *);
void P13BoardEnumDelay(void *,uint32_t);

/* Direct-root keyboard only. Entire object must remain allocated if quarantined.
 * Caller provides an already owned, safely powered host and a service callback
 * which continuously monitors source and attachment. This does not provide
 * an independent shutdown mechanism, hub support or a Windows USB HCD. */
P13_ENUM_RESULT P13BoardRootEnumerateKeyboard(P13_BOARD_ROOT_ENUM *,
                                             P13_KEYBOARD_ROUTE *);
#endif
