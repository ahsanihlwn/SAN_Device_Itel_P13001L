/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_TIMING_H
#define FT8205_MTK_SPI_TIMING_H
#include "MtkSpiPlan.h"
typedef struct { uint32_t Cfg0, Cfg1, Cfg2; } MTK_SPI_TIMING;
/* Pure encoder for the stock enhanced-timing default CS profile. Cfg1Before
 * preserves fields outside the CS idle byte. No registers are accessed. */
int MtkSpiEncodeTiming(const MTK_SPI_PLAN *Plan, uint32_t Cfg1Before,
                       MTK_SPI_TIMING *Out);
#endif
