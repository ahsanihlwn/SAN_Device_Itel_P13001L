/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_GPU_THERMAL_H
#define P13001L_GPU_THERMAL_H

#include <stdint.h>

/* Stock LVTS controller 2 and converted GPU1/GPU2 channels. The clock is
   shared with the board's INFRA provider and queried through firmware. */
#define P13001L_GPU_LVTS_BASE      0x1100B200U
#define P13001L_GPU_LVTS_LENGTH    0x100U
#define P13001L_GPU_LVTS_MONITOR   0x000U
#define P13001L_GPU_LVTS_EDATA2    0x054U
#define P13001L_GPU_LVTS_EDATA1    0x058U
#define P13001L_GPU_LVTS_SAMPLE2   0x090U
#define P13001L_GPU_LVTS_SAMPLE1   0x094U
#define P13001L_GPU_LVTS_CLOCK     0x0E4U
#define P13001L_GPU_LVTS_GATE      0x400U
#define P13001L_GPU_LVTS_VALID     0x10000U
#define P13001L_GPU_PASSIVE_MC     85000
#define P13001L_GPU_RESUME_MC      83000

static inline int32_t
P13001LGpuThermalMilliC (uint32_t Golden, uint32_t Sample)
{
  uint32_t Raw = Sample & 0xFFFFU;
  if (Golden == 0 || Golden >= 0xFF || Sample == UINT32_MAX ||
      (Sample & P13001L_GPU_LVTS_VALID) == 0 || Raw == 0) {
    return INT32_MIN;
  }
  uint64_t Delta = (250460ULL * Raw + 16383U) >> 14;
  return (int32_t)(Golden * 500U + 250460U) - (int32_t)Delta;
}

/* Boost cools back in below the stock hysteresis point. An invalid or
   expired sample closes the gate, and an unchanged cached sample cannot
   extend its own lifetime. */
static inline uint64_t
P13001LGpuBoostDeadline (uint64_t Previous, uint64_t Now, uint64_t SampleQpc,
                        uint64_t MaxAge, int32_t FirstMc, int32_t SecondMc)
{
  if (SampleQpc == 0 || SampleQpc > Now || Now - SampleQpc >= MaxAge ||
      MaxAge > UINT64_MAX - SampleQpc || FirstMc == INT32_MIN || SecondMc == INT32_MIN) {
    return 0;
  }
  const int32_t Ceiling = Previous > Now ? P13001L_GPU_PASSIVE_MC : P13001L_GPU_RESUME_MC;
  return FirstMc < Ceiling && SecondMc < Ceiling ? SampleQpc + MaxAge : 0;
}

#endif
