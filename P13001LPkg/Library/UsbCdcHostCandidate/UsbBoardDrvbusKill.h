/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_BOARD_DRVBUS_KILL_H
#define P13001L_BOARD_DRVBUS_KILL_H
#include <Uefi.h>
typedef struct {
 VOID *Context;int (*PinLeaseValid)(VOID *);
 UINTN GpioBase;BOOLEAN Open,Attempted,PinLow,Fault;
} P13_BOARD_DRVBUS_KILL;
/* FDT and pin ownership must match before this can be used. The pin callback
 * and MMIO operations must be nonblocking at TPL_NOTIFY. This only attempts
 * to lower the named GPIO while the CPU runs. Neither pin-low nor successful
 * MMIO proves actual VBUS-off, board wiring, or crash-safe cutoff. */
EFI_STATUS P13BoardDrvbusKillOpen(P13_BOARD_DRVBUS_KILL *,CONST VOID *Fdt,UINT32 FdtSize,
 VOID *Context,int (*PinLeaseValid)(VOID *));
VOID P13BoardDrvbusEmergencyOff(VOID *Context);
#endif
