/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_RECOVERY_GUARD_H
#define P13001L_RECOVERY_GUARD_H
#include "BootInfo.h"
#define MTK_GUARD_MAGIC 0x44524155474b544dULL
#define MTK_GUARD_BASE 0x10007000ULL
#define MTK_GUARD_MARKER 0x10007024ULL
typedef struct {
  MTK_U64 Magic;
  MTK_U32 Version,Armed,OriginalMode,OriginalLength,OriginalMarker,Seconds;
} MTK_GUARD_STATE;
typedef MTK_U32 (*MTK_GUARD_READ)(MTK_U64 Address,void *Context);
typedef void (*MTK_GUARD_WRITE)(MTK_U64 Address,MTK_U32 Value,void *Context);
int MtkGuardArm(MTK_GUARD_STATE *State,MTK_U32 Seconds,MTK_GUARD_READ Read,MTK_GUARD_WRITE Write,void *Context);
int MtkGuardDisarm(MTK_GUARD_STATE *State,MTK_GUARD_READ Read,MTK_GUARD_WRITE Write,void *Context);
void MtkGuardPet(const MTK_GUARD_STATE *State,MTK_GUARD_WRITE Write,void *Context);
#endif
