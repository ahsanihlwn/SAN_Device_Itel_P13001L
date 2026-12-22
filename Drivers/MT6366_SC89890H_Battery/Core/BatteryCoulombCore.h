/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_BATTERY_COULOMB_CORE_H
#define MT6789_BATTERY_COULOMB_CORE_H
#include "BatteryGaugeCore.h"
/* Portable conversion of two already-latched counter words using the stock
 * gauge's integer convention and explicit calibration. This is not a hardware
 * reader, a percentage estimate, or proof the counter survived a reset. */
int Mt6366GaugeDecodeCoulomb(MT6366_GAUGE_U16 low, MT6366_GAUGE_U16 high,
                          MT6366_GAUGE_U32 r_fg, MT6366_GAUGE_U32 tune,
                          MT6366_GAUGE_I32 *stock_units);
#endif
