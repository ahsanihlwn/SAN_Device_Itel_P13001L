/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_POWER_IDLE_DIAG_H
#define P13_POWER_IDLE_DIAG_H
#include <Uefi.h>
#define P13_POWER_IDLE_GUID {0x6e8400d1,0x8035,0x49b3,{0x91,0x35,0x50,0x31,0x33,0x49,0x44,0x4c}}
typedef struct {
  UINT32 Version,Size;
  UINT64 CounterHz,Started,Ticks,IdleCalls,WfiCalls,Fallbacks,SleepTicks;
  UINT64 LastDaif,LastPhysicalCtl,LastVirtualCtl;
  BOOLEAN Stopped;
} P13_POWER_IDLE_DIAG;
#endif
