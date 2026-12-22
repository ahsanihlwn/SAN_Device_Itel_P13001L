/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_PLAN_H
#define FT8205_MTK_SPI_PLAN_H
#include <stdint.h>

/* Pure planning only: no controller access, GPIO, clocks or DMA. The FIFO
 * width and enhanced timing fields follow the supplied MT6789 SPI reference.
 * SourceHz must be a measured/validated controller input, not the peripheral's
 * 6 MHz device-tree ceiling. Chunk boundaries do not prove CS continuity.
 */
#define MTK_SPI_FIFO_BYTES 32u
#define MTK_SPI_MAX_TRANSFER 4096u
typedef struct {
  uint32_t SourceHz;
  uint32_t MaximumHz;
  uint32_t HalfPeriodClocks;
  uint32_t DefaultCsClocks;
  uint32_t TransferBytes;
  uint32_t ChunkCount;
} MTK_SPI_PLAN;
typedef struct { uint32_t Offset; uint32_t Length; } MTK_SPI_CHUNK;

/* Returns 1 on success; output remains unchanged on invalid inputs. */
int MtkSpiPlan(uint32_t SourceHz, uint32_t MaximumHz, uint32_t TransferBytes,
               MTK_SPI_PLAN *Out);
int MtkSpiPlanChunk(const MTK_SPI_PLAN *Plan, uint32_t Index, MTK_SPI_CHUNK *Out);
#endif
