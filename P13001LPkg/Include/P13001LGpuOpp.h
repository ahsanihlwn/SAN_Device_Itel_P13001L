/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_GPU_OPP_H
#define P13001L_GPU_OPP_H

#include <stdint.h>
#include "P13001LClockData.h"

#define P13001L_MFG_PCW_MASK      0x003FFFFFU
#define P13001L_MFG_POSTDIV_SHIFT 24U
#define P13001L_MFG_POSTDIV_MASK  0x07000000U

typedef struct {
  uint32_t Hz;
  uint32_t VgpuUv;
  uint32_t VsramUv;
  uint32_t PostdivShift;
} P13001L_GPU_OPP;

#define GPU_OPP(Hz, Vgpu, Vsram, Divide) { Hz, Vgpu, Vsram, Divide },
static const P13001L_GPU_OPP P13001LNominalGpuOpps[] = { P13001L_GPU_NOMINAL_OPPS (GPU_OPP) };
#undef GPU_OPP

static inline const P13001L_GPU_OPP *
P13001LFindNominalGpuOpp (uint32_t FrequencyHz)
{
  for (uint32_t Index = 0; Index < sizeof (P13001LNominalGpuOpps) / sizeof (P13001LNominalGpuOpps[0]); ++Index) {
    if (P13001LNominalGpuOpps[Index].Hz == FrequencyHz) {
      return &P13001LNominalGpuOpps[Index];
    }
  }
  return 0;
}

/* The stock OPP constrains the request. The caller verifies the actual rails,
   active clock route, silicon segment, temperature and clock ownership. */
static inline uint32_t
P13001LMfgRateForOpp (const P13001L_GPU_OPP *Opp, uint32_t VgpuUv, uint32_t VsramUv)
{
  if (Opp == 0 || Opp->VgpuUv > VgpuUv || Opp->VsramUv > VsramUv || Opp->PostdivShift > 7) {
    return 0;
  }
  const uint32_t Divide = Opp->PostdivShift;
  const uint64_t Pcw = (((uint64_t)Opp->Hz << (14U + Divide)) + 13000000U) / 26000000U;
  return Pcw != 0 && Pcw <= P13001L_MFG_PCW_MASK ?
         (Divide << P13001L_MFG_POSTDIV_SHIFT) | (uint32_t)Pcw : 0;
}

static inline uint32_t
P13001LNominalMfgRate (uint32_t FrequencyHz, uint32_t VgpuUv, uint32_t VsramUv)
{
  return P13001LMfgRateForOpp (P13001LFindNominalGpuOpp (FrequencyHz), VgpuUv, VsramUv);
}

#endif
