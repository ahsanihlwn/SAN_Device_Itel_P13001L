/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_BATTERY_GAUGE_IO_H
#define MT6789_BATTERY_GAUGE_IO_H
#include "BatteryAdcCore.h"

enum { MTK_BAT_GIO_OK = 0, MTK_BAT_GIO_INVALID = -1, MTK_BAT_GIO_BUSY = -2,
       MTK_BAT_GIO_IO_CLEAN = -3, MTK_BAT_GIO_TIMEOUT_CLEAN = -4,
       MTK_BAT_GIO_UNSAFE = -5 };

/* Experimental latch protocol for the stock MT6358-compatible gauge. The
 * adapter must validate the board, serialize PMIC access, bound each wrapper
 * operation, and provide recovery if a transaction or cleanup is uncertain.
 * A non-idle control register is rejected before any PMIC gauge write.
 * MTK_BAT_GIO_UNSAFE means the latch or wrapper state is not known to be restored.
 * On every failure, *raw is unchanged. This does not report calibrated current. */
int Mt6366GaugeReadLatched(const MT6366_ADC_IO *io, MT6366_ADC_U16 *raw);
#endif
