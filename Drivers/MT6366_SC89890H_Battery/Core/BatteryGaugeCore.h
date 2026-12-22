/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_BATTERY_GAUGE_CORE_H
#define MT6789_BATTERY_GAUGE_CORE_H
#ifdef MTK_BAT_BATTERY_EDK2
#include <Uefi.h>
typedef UINT16 MT6366_GAUGE_U16;
typedef UINT32 MT6366_GAUGE_U32;
typedef INT32 MT6366_GAUGE_I32;
typedef INT64 MT6366_GAUGE_I64;
#else
#include <stdint.h>
typedef uint16_t MT6366_GAUGE_U16;
typedef uint32_t MT6366_GAUGE_U32;
typedef int32_t MT6366_GAUGE_I32;
typedef int64_t MT6366_GAUGE_I64;
#endif
enum { MT6366_GAUGE_OK = 0, MT6366_GAUGE_INVALID = -1, MT6366_GAUGE_RANGE = -2 };
/* Converts a latched MT6358 fuel-gauge current sample using validated
 * device-specific shunt and tune values. Output unit is 0.1 mA; positive
 * corresponds to charging per the reference. This does not read hardware,
 * infer calibration, or report a battery percentage. */
int Mt6366GaugeDecodeCurrent(MT6366_GAUGE_U16 raw, MT6366_GAUGE_U32 r_fg,
                          MT6366_GAUGE_U32 tune, MT6366_GAUGE_I32 *current);
#endif
