/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkSpiPlan.h"
#include <stddef.h>

int MtkSpiPlan(uint32_t SourceHz, uint32_t MaximumHz, uint32_t TransferBytes,
               MTK_SPI_PLAN *Out)
{
  MTK_SPI_PLAN Plan;
  uint64_t Divisor, Half;
  if (Out == NULL || SourceHz == 0 || MaximumHz == 0 || TransferBytes == 0 ||
      TransferBytes > MTK_SPI_MAX_TRANSFER) return 0;
  /* Ceiling arithmetic in 64 bits: avoid exceeding the requested bus rate. */
  Divisor = ((uint64_t)SourceHz + MaximumHz - 1u) / MaximumHz;
  Half = (Divisor + 1u) / 2u;
  /* Default CS idle uses an 8-bit cycles-minus-one field on this profile. */
  if (Half == 0 || Half > 128u) return 0;
  Plan.SourceHz = SourceHz;
  Plan.MaximumHz = MaximumHz;
  Plan.HalfPeriodClocks = (uint32_t)Half;
  Plan.DefaultCsClocks = (uint32_t)(2u * Half);
  Plan.TransferBytes = TransferBytes;
  Plan.ChunkCount = (TransferBytes + MTK_SPI_FIFO_BYTES - 1u) / MTK_SPI_FIFO_BYTES;
  *Out = Plan;
  return 1;
}

int MtkSpiPlanChunk(const MTK_SPI_PLAN *Plan, uint32_t Index, MTK_SPI_CHUNK *Out)
{
  MTK_SPI_CHUNK Chunk;
  uint32_t Remaining;
  if (Plan == NULL || Out == NULL || Plan->TransferBytes == 0 ||
      Plan->TransferBytes > MTK_SPI_MAX_TRANSFER ||
      Plan->ChunkCount != (Plan->TransferBytes + MTK_SPI_FIFO_BYTES - 1u) / MTK_SPI_FIFO_BYTES ||
      Index >= Plan->ChunkCount) return 0;
  Chunk.Offset = Index * MTK_SPI_FIFO_BYTES;
  Remaining = Plan->TransferBytes - Chunk.Offset;
  Chunk.Length = Remaining < MTK_SPI_FIFO_BYTES ? Remaining : MTK_SPI_FIFO_BYTES;
  *Out = Chunk;
  return 1;
}
