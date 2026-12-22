/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_LONG_TRANSFER_H
#define FT8205_MTK_SPI_LONG_TRANSFER_H
#include "MtkSpiProbe.h"

/* Experimental callback-based transport. Does not establish ownership or
 * controller timing and has not been validated on hardware for long frames.
 * Caller must discard all Rx bytes unless the entire transaction succeeds. */
#define MTK_SPI_LONG_MAX_BYTES 32762u
typedef int (*MTK_SPI_PROGRESS)(void *Context);
MTK_SPI_PROBE_RESULT MtkSpiLongTransfer(const MTK_SPI_PROBE_IO *Io,
    const uint8_t *Tx, uint8_t *Rx, uint32_t Length,
    MTK_SPI_PROGRESS Progress);
#endif
