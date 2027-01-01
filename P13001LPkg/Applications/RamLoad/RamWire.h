/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_RAM_WIRE_H
#define P13001L_RAM_WIRE_H
#include <Uefi.h>
#ifndef RAM_MAX_IMAGE
#define RAM_MAX_IMAGE 0x40000000ULL
#endif
#define RAM_MAX_CHUNK 16384U
typedef struct {UINT32 Type,Sequence,Length,Crc;UINT64 Offset;} RAM_FRAME;
BOOLEAN RamDecode(CONST UINT8 Bytes[32],UINT32 Expected,RAM_FRAME *Frame);
BOOLEAN RamDataRange(CONST RAM_FRAME *Frame,UINT64 Position,UINT64 Size);
#endif
