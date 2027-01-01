/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_HOST_CDC_OWNER_H
#define P13001L_USB_HOST_CDC_OWNER_H
#include <Uefi.h>
#include "UsbConsoleHostHandoff.h"
#include "../UsbRoleOwnershipLib/UsbHostLifecycle.h"
typedef struct {
 VOID *Context;
 int (*SourceOff)(VOID *);
 int (*EnableSource)(VOID *);
 int (*InitializeHost)(VOID *);
 int (*StopHost)(VOID *);
 int (*DisableSource)(VOID *);
 /* Proves controller/PHY and all endpoints no longer belong to host. */
 int (*HostStopped)(VOID *);
} P13_USB_HOST_BOARD_IO;
typedef struct {
 P13001L_USB_HOST_HANDOFF *Handoff;
 P13_USB_HOST_BOARD_IO Board;
 BOOLEAN Initialized,Detached,Restored,Fault;
} P13_USB_HOST_CDC_OWNER;
/* Wires the private bridge protocol into the lifecycle used by the keyboard
 * host. Board power, independent crash cutoff, MMIO ownership and scheduler
 * remain mandatory caller-supplied implementations; no I/O occurs here. */
EFI_STATUS P13UsbHostCdcOwnerInit(P13_USB_HOST_CDC_OWNER *,P13001L_USB_HOST_HANDOFF *,
                                 CONST P13_USB_HOST_BOARD_IO *,P13_HOST_LIFECYCLE_IO *);
#endif
