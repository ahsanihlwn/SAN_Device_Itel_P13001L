/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_HUB_ENUMERATE_H
#define P13001L_USB_BOARD_HUB_ENUMERATE_H
#include "UsbBoardRootEnumerate.h"
#include "../UsbDescriptorLib/UsbKeyboardHubScan.h"
typedef struct {
 P13_BOARD_ROOT_ENUM Root;
 BOOLEAN HubConfigured,SingleTtVerified,HubRouteVerified,Fault;
} P13_BOARD_HUB_ENUM;
/* Experimental one-tier scanner using the bounded board EP0 adapter. The
 * caller must own a safely powered, monitored host, prove hub aggregate power
 * budget and supply root reset/service callbacks. HS hubs must be single-TT.
 * Caller retains the entire object on error; no physical hub is proven here. */
P13_ROUTE_RESULT P13BoardEnumerateKeyboardViaHub(P13_BOARD_HUB_ENUM *,int power_budget_verified,
                                                  UINT8 max_ports,P13_KEYBOARD_ROUTE *);
#endif
