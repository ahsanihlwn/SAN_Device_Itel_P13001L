/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_PHY_HOST_H
#define P13001L_USB_BOARD_PHY_HOST_H
#include <Uefi.h>
#include "UsbBoard.h"
#include "../UsbPhyRoleProbe/UsbPhyHostLease.h"
typedef struct {
 USB_BOARD Board;
 P13_PHY_HOST_LEASE Lease;
 VOID *Context;
 int (*ExclusiveAndSafe)(VOID *);
 BOOLEAN Fault;
} P13_BOARD_PHY_HOST;
/* Experimental host-mode register sequence, derived from the shipped
 * musb_hdrc and phy-mtk-tphy modules. The caller proves from the current FDT
 * that all four host eye/rev6 properties and special-PHY settings are absent;
 * owns and electrically detaches CDC, the controller and PHY; validates clocks,
 * source and independent crash-safe shutdown; and supplies a fresh exact
 * expected PHY value. Caller must clear MUSB DEVCTL.SESSION before entry and
 * again after stopping the host, before Leave. Entry sets SESSION between
 * mode-0 and TPHY host preparation, matching stock do_host_work ordering.
 * This is neither full USB host startup nor native-tested. */
EFI_STATUS P13BoardPhyHostEnter(P13_BOARD_PHY_HOST *,CONST VOID *Fdt,UINT32 FdtSize,
 int (*ExclusiveAndSafe)(VOID *),VOID *Context,int no_host_tuning_properties,UINT32 expected);
EFI_STATUS P13BoardPhyHostLeave(P13_BOARD_PHY_HOST *);
#endif
