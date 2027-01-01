/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_HOST_WAIT_CDC_OWNER_H
#define P13001L_USB_HOST_WAIT_CDC_OWNER_H
#include <Uefi.h>
#include "UsbConsoleHostHandoff.h"
#include "../UsbRoleOwnershipLib/UsbHostHandoffWait.h"
typedef struct {
 VOID *Context;
 int (*CutoffReady)(VOID *);
 int (*LocalSourceOff)(VOID *);
 int (*PrepareWait)(VOID *);
 int (*PollSource)(VOID *);
 int (*StartHost)(VOID *);
 int (*StopHost)(VOID *);
 int (*HostStopped)(VOID *);
 int (*DisableSource)(VOID *);
 int (*RestoreDeviceRole)(VOID *);
 int (*DeviceRoleSafe)(VOID *);
 VOID (*EmergencyOff)(VOID *);
} P13_WAIT_BOARD_IO;
typedef struct {
 P13001L_USB_HOST_HANDOFF *Handoff;
 P13_WAIT_BOARD_IO Board;
 BOOLEAN Initialized,Detached,Fault;
} P13_WAIT_CDC_OWNER;
/* Model composition only. DeviceRoleSafe must validate the board role and
 * conditions for CDC. Independent hardware power cutoff and board callbacks
 * have not been proven or supplied by this adapter. */
EFI_STATUS P13WaitCdcOwnerInit(P13_WAIT_CDC_OWNER *,P13001L_USB_HOST_HANDOFF *,
                               CONST P13_WAIT_BOARD_IO *,P13_HANDOFF_WAIT_IO *);
#endif
