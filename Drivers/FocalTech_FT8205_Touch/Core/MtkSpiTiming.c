/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkSpiTiming.h"
#include <stddef.h>
int MtkSpiEncodeTiming(const MTK_SPI_PLAN *Plan, uint32_t Cfg1Before,
                       MTK_SPI_TIMING *Out)
{
  MTK_SPI_PLAN Valid; MTK_SPI_TIMING Encoded; uint32_t Half, Cs;
  if (!Plan || !Out || !MtkSpiPlan(Plan->SourceHz,Plan->MaximumHz,
                                   Plan->TransferBytes,&Valid) ||
      Plan->HalfPeriodClocks != Valid.HalfPeriodClocks ||
      Plan->DefaultCsClocks != Valid.DefaultCsClocks ||
      Plan->ChunkCount != Valid.ChunkCount) return 0;
  Half=Valid.HalfPeriodClocks-1U; Cs=Valid.DefaultCsClocks-1U;
  Encoded.Cfg0 = Cs | (Cs << 16);
  Encoded.Cfg1 = (Cfg1Before & ~0xffU) | Cs;
  Encoded.Cfg2 = Half | (Half << 16);
  *Out=Encoded; return 1;
}
