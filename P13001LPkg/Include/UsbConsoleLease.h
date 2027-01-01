/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_CONSOLE_LEASE_H
#define P13001L_USB_CONSOLE_LEASE_H
#include <Uefi.h>
#define P13001L_USB_LEASE_GUID {0x40e44ecd,0xd01c,0x45a8,{0xb7,0x95,0xa4,0x0f,0x37,0x25,0x8c,0x35}}
typedef struct {
 UINT32 Version,Size;
 EFI_STATUS (EFIAPI *Pause)(VOID);
 /* Only after the caller has fully restored CDC controller and PHY state. */
 EFI_STATUS (EFIAPI *ResumeRestored)(VOID);
} P13001L_USB_LEASE;
#endif
