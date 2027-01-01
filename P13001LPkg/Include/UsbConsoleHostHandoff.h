/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_CONSOLE_HOST_HANDOFF_H
#define P13001L_USB_CONSOLE_HOST_HANDOFF_H
#include <Uefi.h>
#define P13001L_USB_HOST_HANDOFF_GUID {0x5f86ac3e,0x1fbf,0x4f42,{0x9a,0xf0,0xa8,0x14,0xdd,0xa2,0x02,0x6f}}
typedef int (EFIAPI *P13001L_USB_RESTORE_GUARD)(VOID *Context);
typedef struct {
 UINT32 Version,Size;
 /* Pause and electrically detach CDC. Failure may quarantine the bridge. */
 EFI_STATUS (EFIAPI *Acquire)(VOID);
 /* The guard returns 1 only when host/endpoint ownership is quiesced and
  * independently observed source power is safe for CDC device mode. Its
  * guarantee and exclusive access must hold during the whole operation.
  * Both calls are serialized and made at TPL_APPLICATION. */
 EFI_STATUS (EFIAPI *Restore)(P13001L_USB_RESTORE_GUARD Guard,VOID *Context);
} P13001L_USB_HOST_HANDOFF;
#endif
