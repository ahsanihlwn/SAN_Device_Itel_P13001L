/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_D0_H
#define FT8205_MTK_SPI_D0_H
#include "MtkSpiProbe.h"
/* One bounded stock D0 recovery-state read. The caller must guard the board,
 * bus ownership, clock, reset and watchdog; response status and CRC required. */
MTK_SPI_PROBE_RESULT MtkSpiProbeD0(const MTK_SPI_PROBE_IO *Io,uint8_t Rx[10]);
#endif
