/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_HOST_PIO_H
#define P13001L_USB_BOARD_HOST_PIO_H
#include <Uefi.h>
#include "UsbBoard.h"
#include "../MusbHostControlLib/MusbHostPio.h"
#include "../MusbHostControlLib/MusbEp0TargetApply.h"

typedef struct {
 USB_BOARD Board;
 P13_MUSB_PIO Pio;
 P13_MUSB_REG_IO Registers;
 P13_CONTROL_IO Control;
 VOID *OwnerContext;
 int (*OwnerAndPowerValid)(VOID *);
 BOOLEAN Ready,Fault;
} P13_BOARD_HOST_PIO;

/* Experimental physical EP0 transport. The caller must have already safely
 * paused and electrically detached CDC, acquired exclusive controller/PHY
 * ownership, configured clocks, role, FIFO and target, established monitored
 * VBUS with an independent off mechanism, and serialize every access. The
 * guard must be bounded and return 1 only while all those conditions hold.
 * This only wires MMIO for EP0 and cannot establish any prerequisite itself.
 * Never use on hardware without validation of the complete owner path. */
EFI_STATUS P13BoardHostPioOpen(P13_BOARD_HOST_PIO *,CONST VOID *Fdt,UINT32 FdtSize,
                              int (*OwnerAndPowerValid)(VOID *),VOID *OwnerContext);
int P13BoardHostPioHealthy(VOID *);
int P13BoardHostPioStopped(VOID *);
/* Applies an already validated EP0 route only when EP0 is demonstrably idle.
 * An uncertain readback latches failure; caller owns recovery and source-off. */
P13_TARGET_RESULT P13BoardHostPioTarget(P13_BOARD_HOST_PIO *,
                                        CONST P13_MUSB_EP0_TARGET *,int root_high_speed);
#endif
