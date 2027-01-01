/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_GPU_DVFS_HANDOFF_H
#define P13001L_GPU_DVFS_HANDOFF_H

#include "../../Experimental/GpuClockProbe/GpuClockTrial.h"

/* EFI_ABORTED means that the original state could not be verified. */
EFI_STATUS P13001LPrepareGpuDvfs (OUT GPU_CLOCK_SNAPSHOT *OriginalClock);
EFI_STATUS P13001LRestoreGpuDvfs (IN CONST GPU_CLOCK_SNAPSHOT *OriginalClock);

#endif
