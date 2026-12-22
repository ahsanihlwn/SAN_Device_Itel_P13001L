/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_MTK_SPI_BOOT_ID_H
#define FT8205_MTK_SPI_BOOT_ID_H
#include "MtkSpiProbe.h"
/* One bounded stock 0x90 boot-ID read, 11 wire bytes; caller owns board,
 * clock, reset and watchdog guards and must validate response status/CRC. */
MTK_SPI_PROBE_RESULT MtkSpiProbeBootId(const MTK_SPI_PROBE_IO *Io,uint8_t Rx[11]);
#endif
