/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_BATTERY_COULOMB_IO_H
#define MT6789_BATTERY_COULOMB_IO_H
#include "BatteryGaugeIo.h"
/* Isolated callback-driven prototype. Caller must validate board, serialize
 * ownership and provide bounded I/O and recovery for MTK_BAT_GIO_UNSAFE. */
int Mt6366GaugeReadCoulombLatched(const MT6366_ADC_IO *io, MT6366_ADC_U16 *low,
                               MT6366_ADC_U16 *high);
#endif
