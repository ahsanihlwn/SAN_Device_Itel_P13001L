/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryGaugeCore.h"

int Mt6366GaugeDecodeCurrent(MT6366_GAUGE_U16 raw, MT6366_GAUGE_U32 r_fg,
                          MT6366_GAUGE_U32 tune, MT6366_GAUGE_I32 *current) {
  MT6366_GAUGE_I64 magnitude, value;
  if (!current || !r_fg || !tune) return MT6366_GAUGE_INVALID;
  /* Stock driver's signed encoding uses 65535 - raw for negative values. */
  magnitude = raw > 32767U ? 65535U - raw : raw;
  value = magnitude * 381470 / 100000;
  if (raw > 32767U) value = -value;
  if (r_fg != 100U) value = value * 100 / r_fg;
  value = value * tune / 1000;
  if (value < (-2147483647LL - 1) || value > 2147483647LL)
    return MT6366_GAUGE_RANGE;
  *current = (MT6366_GAUGE_I32)value;
  return MT6366_GAUGE_OK;
}
