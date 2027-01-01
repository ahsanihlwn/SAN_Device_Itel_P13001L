/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Base.h>
#include <Library/IoLib.h>
#include <Library/SerialPortLib.h>
#include "BootInfo.h"
#include "BootLayout.h"

#define UART_BASE 0x11002000
#define UART_LSR (UART_BASE + 0x14)

RETURN_STATUS EFIAPI SerialPortInitialize(VOID) {
  if (!MtkTraceReady()) MtkTraceAttach((CONST VOID *)(UINTN)P13001L_INFO_BASE, 0);
  return RETURN_SUCCESS;
}

UINTN EFIAPI SerialPortWrite(UINT8 *Buffer, UINTN NumberOfBytes) {
  UINTN I, Tries;
  if (Buffer == NULL) return 0;
  SerialPortInitialize();
  MtkTraceAppend(Buffer, NumberOfBytes);
  for (I = 0; I < NumberOfBytes; ++I) {
    for (Tries = 0; Tries < 100000; ++Tries)
      if (MmioRead32(UART_LSR) & 0x20) break;
    if (Tries == 100000) return I;
    MmioWrite8(UART_BASE, Buffer[I]);
  }
  return NumberOfBytes;
}

UINTN EFIAPI SerialPortRead(UINT8 *Buffer, UINTN NumberOfBytes) {
  UINTN I;
  if (Buffer == NULL) return 0;
  for (I = 0; I < NumberOfBytes && (MmioRead32(UART_LSR) & 1); ++I)
    Buffer[I] = MmioRead8(UART_BASE);
  return I;
}

BOOLEAN EFIAPI SerialPortPoll(VOID) { return (MmioRead32(UART_LSR) & 1) != 0; }

RETURN_STATUS EFIAPI SerialPortSetControl(UINT32 Control) { return RETURN_UNSUPPORTED; }
RETURN_STATUS EFIAPI SerialPortGetControl(UINT32 *Control) { return RETURN_UNSUPPORTED; }
RETURN_STATUS EFIAPI SerialPortSetAttributes(
  UINT64 *BaudRate, UINT32 *ReceiveFifoDepth, UINT32 *Timeout,
  EFI_PARITY_TYPE *Parity, UINT8 *DataBits, EFI_STOP_BITS_TYPE *StopBits) {
  /* Preserve LK's baud and pin/clock setup. No claim of programmable UART mode. */
  return RETURN_UNSUPPORTED;
}
