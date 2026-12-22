/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MID_POGO_DOCK_KEYS_H
#define MID_POGO_DOCK_KEYS_H
#ifdef MTK_DOCK_EDK2
#include <Base.h>
typedef UINT8 DK_U8;
typedef UINT16 DK_U16;
typedef UINT64 DK_U64;
#else
#include <stdint.h>
typedef uint8_t DK_U8;
typedef uint16_t DK_U16;
typedef uint64_t DK_U64;
#endif
typedef struct {
  DK_U8 Packet[10], Count, Keys[6], Modifiers, Toggles, Repeat;
  DK_U64 LastByteMs, RepeatMs, Reports;
} DOCK_KEYS;
typedef void (*DOCK_EMIT)(void *Context, DK_U16 Scan, DK_U16 Unicode, DK_U8 Modifiers, DK_U8 Toggles);
void DockKeysReset(DOCK_KEYS *State);
void DockKeysFeed(DOCK_KEYS *State, DK_U8 Byte, DK_U64 NowMs, DOCK_EMIT Emit, void *Context);
void DockKeysTick(DOCK_KEYS *State, DK_U64 NowMs, DOCK_EMIT Emit, void *Context);
#endif
