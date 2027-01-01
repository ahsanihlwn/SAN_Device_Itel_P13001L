/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_FHCTL_QUERY_H
#define P13001L_FHCTL_QUERY_H

#include "GpuClockTrial.h"

EFI_STATUS P13001LQueryFhctlTransactionId (CONST GPU_CLOCK_IO *Io, UINT32 *TransactionId);
EFI_STATUS P13001LHopFhctlMfgPcw (
  CONST GPU_CLOCK_IO *Io, UINT32 Rate, UINT8 TransactionId, UINT32 *Readback
  );
EFI_STATUS P13001LDisableFhctlMfgSsc (CONST GPU_CLOCK_IO *Io, UINT8 TransactionId);

#endif
