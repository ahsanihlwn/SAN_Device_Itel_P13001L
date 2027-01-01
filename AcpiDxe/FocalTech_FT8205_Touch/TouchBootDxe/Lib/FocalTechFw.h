/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_FOCALTECH_FW_H
#define P13001L_FOCALTECH_FW_H
#include <stddef.h>
#include <stdint.h>
/* Pure planning primitives for the stock 82:C5 normal DPRAM path. No device,
 * GPIO, SPI, delay, firmware selection or writes are performed here. */
#define P13_FTS_FW_MAX_BYTES 0x20000u
#define P13_FTS_FW_CHUNK_BYTES 0x7ff0u
typedef struct {uint32_t PramBytes;uint32_t ChunkCount;} P13_FTS_FW_PLAN;
/* Inputs/outputs must not overlap. Outputs remain unchanged on failure. */
int P13FtsFwPlan(const uint8_t *Fw,size_t Size,P13_FTS_FW_PLAN *Out);
int P13FtsFwChunk(const P13_FTS_FW_PLAN *Plan,uint32_t Index,uint32_t *Offset,uint32_t *Length);
/* Stock fts_write command plus payload, three trailing bytes; max payload
 * 0x7ff0. Tx and Data must not overlap. */
int P13FtsBuildWrite(uint8_t Command,const uint8_t *Data,uint32_t Length,
                     uint8_t *Tx,size_t Capacity,size_t *Written);
/* ECC of big-endian byte pairs, initial 0, 16 rounds of reflected 0x8408.
 * Size must be even; the protocol's independent response CRC is different. */
int P13FtsFwEcc(const uint8_t *Data,size_t Size,uint16_t *Out);
#endif
