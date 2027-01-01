/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_POGO_DIAG_H
#define P13001L_POGO_DIAG_H
#define P13001L_POGO_DIAG_GUID \
  {0x5a7a67cc,0xc0c1,0x41be,{0xb1,0x9e,0xa4,0x15,0x7c,0x13,0xa0,0x22}}
typedef struct {
  UINT32 Polls, TimerPolls, RxBytes, RxErrors, Packets, Emitted, Reads;
  UINT32 Lsr, Present, Powered, DockChanges, PowerChanges;
  UINT32 Queued, Partial, Modifiers, Repeat, RxMux, ClockGated, Lcr, Dma;
  UINT32 Feature, Divisor, Efr;
  UINT32 AgeMs, FirstRxMs, SilentMs, TxMux, RxIes, PowerOut;
  UINT8 Raw[16];
} P13001L_POGO_STATE;
typedef EFI_STATUS (EFIAPI *P13001L_POGO_SNAPSHOT)(P13001L_POGO_STATE *State);
typedef struct {
  UINT32 Version;
  UINT32 StateSize;
  P13001L_POGO_SNAPSHOT Snapshot;
} P13001L_POGO_DIAG;
#endif
