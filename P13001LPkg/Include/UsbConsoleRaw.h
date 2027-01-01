/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_CONSOLE_RAW_H
#define P13001L_USB_CONSOLE_RAW_H
#include <Uefi.h>
#define P13001L_USB_RAW_GUID {0xf1397ad2,0xe550,0x4452,{0x90,0x65,0x0c,0x09,0x80,0xb6,0x02,0x29}}
typedef struct {
  UINT32 Version, Size;
  EFI_STATUS (EFIAPI *Acquire)(VOID);
  UINTN (EFIAPI *Read)(VOID *Buffer,UINTN Length);
  UINTN (EFIAPI *Write)(CONST VOID *Buffer,UINTN Length);
  BOOLEAN (EFIAPI *Connected)(VOID);
  VOID (EFIAPI *Release)(BOOLEAN Success);
} P13001L_USB_RAW;
#endif
