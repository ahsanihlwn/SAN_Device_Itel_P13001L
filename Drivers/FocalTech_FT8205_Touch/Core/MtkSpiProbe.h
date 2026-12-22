/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_PROBE_H
#define FT8205_MTK_SPI_PROBE_H
#include <stdint.h>
/* Experimental isolated 10-byte FIFO read; NOT yet a hardware driver.
 * Addresses are controller-relative offsets. The caller must independently
 * validate board, GPIO, clocks, exclusive bus ownership and a recovery guard.
 */
typedef struct {
 int (*Read)(void *Context,uint32_t Offset,uint32_t *Value);
 int (*Write)(void *Context,uint32_t Offset,uint32_t Value);
 void (*Stall)(void *Context,uint32_t Microseconds);
 void *Context;
} MTK_SPI_PROBE_IO;
typedef enum { MTK_SPI_PROBE_OK=0,MTK_SPI_PROBE_BAD_ARGUMENT,
 MTK_SPI_PROBE_BUSY,MTK_SPI_PROBE_IO_ERROR,MTK_SPI_PROBE_TIMEOUT,
 MTK_SPI_PROBE_UNEXPECTED_STATUS,MTK_SPI_PROBE_CLEANUP_ERROR } MTK_SPI_PROBE_RESULT;
/* Isolated fixture only: assumes initial config words all zero and active-low
 * CS, MSB first, mode 0, 192MHz nominal source. The 10-byte wire response is
 * returned only after the controller reports the expected pause completion.
 * Caller must additionally validate FocalTech status and CRC. Never replay on
 * native hardware without reviewing callback implementation and preconditions.
 */
MTK_SPI_PROBE_RESULT MtkSpiProbeFirmware(const MTK_SPI_PROBE_IO *Io,uint8_t Rx[10]);
#endif
