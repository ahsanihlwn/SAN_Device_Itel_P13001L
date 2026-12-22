/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_FRAME_PROBE_H
#define FT8205_MTK_SPI_FRAME_PROBE_H
#include "MtkSpiProbe.h"
#define MTK_SPI_FRAME_BYTES 93u
/* A single bounded 93-byte FocalTech frame transfer, three FIFO chunks with
 * controller pause/resume to retain CS. Caller must validate board, resource
 * ownership, clocks, pins, reset and a recovery guard before invocation.
 * Only complete transport success commits Rx; caller must validate CRC/frame. */
MTK_SPI_PROBE_RESULT MtkSpiProbeFrame(const MTK_SPI_PROBE_IO *Io,uint8_t Rx[MTK_SPI_FRAME_BYTES]);
#endif
