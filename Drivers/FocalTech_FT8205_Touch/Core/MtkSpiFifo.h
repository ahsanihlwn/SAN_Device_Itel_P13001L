/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_FIFO_H
#define FT8205_MTK_SPI_FIFO_H
#include <stddef.h>
#include <stdint.h>

/* Pure byte/word conversion for one FIFO chunk, no MMIO or transfer. The
 * controller's 32-byte capacity comes from the reviewed MT6789 stock driver.
 * On failure, output and output count remain untouched. Buffers must not
 * overlap. These helpers do not establish live mode, byte order configuration,
 * chip-select continuity, timeout handling or safe access to the controller. */
int MtkSpiFifoPack(const uint8_t *bytes, size_t length,
                   uint32_t *words, size_t capacity, size_t *word_count);
int MtkSpiFifoUnpack(const uint32_t *words, size_t count,
                     uint8_t *bytes, size_t length);
#endif
