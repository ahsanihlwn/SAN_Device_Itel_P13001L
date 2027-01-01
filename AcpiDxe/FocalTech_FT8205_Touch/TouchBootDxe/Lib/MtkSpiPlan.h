/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_MTK_SPI_PLAN_H
#define P13001L_MTK_SPI_PLAN_H
#include <stdint.h>

/* Pure planning only: no controller access, GPIO, clocks or DMA. The FIFO
 * width and enhanced timing fields follow the supplied MT6789 SPI reference.
 * SourceHz must be a measured/validated controller input, not the peripheral's
 * 6 MHz device-tree ceiling. Chunk boundaries do not prove CS continuity.
 */
#define P13_SPI_FIFO_BYTES 32u
#define P13_SPI_MAX_TRANSFER 4096u
typedef struct {
  uint32_t SourceHz;
  uint32_t MaximumHz;
  uint32_t HalfPeriodClocks;
  uint32_t DefaultCsClocks;
  uint32_t TransferBytes;
  uint32_t ChunkCount;
} P13_SPI_PLAN;
typedef struct { uint32_t Offset; uint32_t Length; } P13_SPI_CHUNK;

/* Returns 1 on success; output remains unchanged on invalid inputs. */
int P13SpiPlan(uint32_t SourceHz, uint32_t MaximumHz, uint32_t TransferBytes,
               P13_SPI_PLAN *Out);
int P13SpiPlanChunk(const P13_SPI_PLAN *Plan, uint32_t Index, P13_SPI_CHUNK *Out);
#endif
