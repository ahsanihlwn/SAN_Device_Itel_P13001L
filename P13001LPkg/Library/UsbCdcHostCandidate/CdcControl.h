/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_CDC_CONTROL_H
#define P13001L_CDC_CONTROL_H
#include <Uefi.h>

// 1209:0001 is reserved by pid.codes for PRIVATE testing, not public distribution.
#define CDC_VID 0x1209
#define CDC_PID 0x0001
typedef enum { CdcStall, CdcDataIn, CdcDataOut, CdcStatus } CDC_REPLY;
typedef enum { CdcNoAction, CdcAddress, CdcConfigure, CdcLine, CdcControlLines,
               CdcClearHalt, CdcSetHalt } CDC_ACTION;
typedef struct {
  UINT8 Buffer[256];
  UINT16 Length, Offset;
  BOOLEAN Zlp, HighSpeed;
  UINT8 Address, Configuration, ControlLines, Halt;
  UINT8 Line[7], PendingLine[7];
  CDC_ACTION Action;
  UINT16 Value;
} CDC_CONTROL;

VOID CdcReset(CDC_CONTROL *C, BOOLEAN HighSpeed);
CDC_REPLY CdcSetup(CDC_CONTROL *C, CONST UINT8 Setup[8]);
BOOLEAN CdcReceiveLine(CDC_CONTROL *C, CONST UINT8 *Data, UINTN Length);
UINTN CdcNextPacket(CDC_CONTROL *C, UINT8 Packet[64], BOOLEAN *Last);
CDC_ACTION CdcComplete(CDC_CONTROL *C);
#endif
