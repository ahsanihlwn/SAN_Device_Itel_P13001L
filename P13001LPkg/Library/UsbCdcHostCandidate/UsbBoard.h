/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_BOARD_H
#define P13001L_USB_BOARD_H
#include <Uefi.h>
typedef struct { UINTN Controller, Phy, Infra, Top, Apmixed; } USB_BOARD;
EFI_STATUS UsbReadBoard(CONST VOID *Fdt, UINT32 Size, USB_BOARD *Board);
#endif
