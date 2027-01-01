/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_UFS_EFI_HANDOFF_H
#define P13_UFS_EFI_HANDOFF_H
#include "BootInfo.h"

typedef struct {
  void *Context;
  MTK_U32 (*Read)(void *,MTK_U32);
  void (*Write)(void *,MTK_U32,MTK_U32);
  void (*DelayUs)(void *,MTK_U32);
  int (*ArmRecovery)(void *);
  int (*DisarmRecovery)(void *);
  /* Firmware callback must not return. Tests may return to inspect refusal. */
  void (*FailStop)(void *);
} P13_UFS_HANDOFF_IO;

/* Synchronous, allocation-free EBS policy. Callbacks must not use Boot Services.
 * 1 permits OS handoff: both lists are stopped/idle and their bases cleared,
 * interrupts disabled, HCE and the initialized link preserved. 0 forbids OS
 * handoff even if a test FailStop callback returns. The caller must never
 * free/reclaim DMA pages or return from EBS on that path. */
int P13UfsEfiHandoff(const P13_UFS_HANDOFF_IO *Io,int SoftwareBusy);
#endif
