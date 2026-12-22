/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MTK_BAT_BATTERY_SNAPSHOT_IO_H
#define MTK_BAT_BATTERY_SNAPSHOT_IO_H
#include "BatteryGaugeIo.h"
typedef struct { MT6366_ADC_U16 current, car_low, car_high; } MT6366_GAUGE_SNAPSHOT;
/* Experimental foreground-only latch. All values are read during one latch
 * window, but hardware atomicity is not established. Caller must validate
 * board, lock PMIC wrapper exclusively, bound callbacks and handle UNSAFE.
 * This is NOT a runtime driver or permission to access PMIC after EBS.
 * Output is unchanged unless both reads and cleanup succeed. */
int Mt6366GaugeReadSnapshotLatched(const MT6366_ADC_IO *io, MT6366_GAUGE_SNAPSHOT *out);
#endif
