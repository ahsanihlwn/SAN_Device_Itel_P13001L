/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_CONSOLE_DIAG_H
#define P13001L_USB_CONSOLE_DIAG_H
#include <Uefi.h>
#define P13001L_USB_DIAG_GUID {0x6c904114,0xa984,0x4e9b,{0xa2,0x25,0x60,0xbc,0xe9,0x48,0x75,0xe2}}
typedef struct {
  UINT32 Version, Size;
  EFI_STATUS InitStatus;
  UINT32 Stage, Controller, HwVersion, Configuration, ControlLines, HighSpeed;
  UINT64 Polls, Resets, Setups, Stalls, RxBytes, TxBytes, TxDropped, RxDropped;
  UINT32 TxQueued, RxQueued, Devctl, Power, Csr0, LastSetup[2];
  UINT32 InfraGate, TopClock, PllControl, PhyDtm0, PhyDtm1;
  UINT32 Ep0State, Ep0Packets, Ep0Bytes, Ep0Acks, Ep0ArmWait;
} P13001L_USB_SNAPSHOT;
typedef EFI_STATUS (EFIAPI *P13001L_USB_SNAPSHOT_FN)(P13001L_USB_SNAPSHOT *Out);
typedef struct { P13001L_USB_SNAPSHOT_FN Snapshot; } P13001L_USB_DIAG;
#endif
