/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MID_POGO_POGO_WIRE_H
#define MID_POGO_POGO_WIRE_H
typedef struct {
  unsigned char Bytes[10], Count;
  unsigned long long LastMs;
} MID_POGO_WIRE;
/* 0=incomplete/rejected, 1=8-byte keyboard, 2=5-byte mouse: buttons,X,Y,wheel,AC pan.
 * Report has room for eight bytes in both cases. */
int MidPogoWireFeed(MID_POGO_WIRE *State, unsigned char Byte,
                unsigned long long NowMs, unsigned char Report[8]);
#endif

