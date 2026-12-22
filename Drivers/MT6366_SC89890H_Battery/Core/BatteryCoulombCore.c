/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryCoulombCore.h"

int Mt6366GaugeDecodeCoulomb(MT6366_GAUGE_U16 low, MT6366_GAUGE_U16 high,
                          MT6366_GAUGE_U32 r_fg, MT6366_GAUGE_U32 tune,
                          MT6366_GAUGE_I32 *stock_units) {
  MT6366_GAUGE_U32 count, negative;
  MT6366_GAUGE_I64 magnitude, value;
  if (!stock_units || !r_fg || !tune) return MT6366_GAUGE_INVALID;
  count = ((MT6366_GAUGE_U32)low >> 11) | (((MT6366_GAUGE_U32)high & 0x7fffU) << 5);
  negative = (MT6366_GAUGE_U32)high >> 15;
  magnitude = (count == 0 || count == 0xfffffU) ? 0 :
              negative ? 0xfffffU - count : count;
  value = (magnitude * 108507 / 1000 / 10 + 5) / 10;
  if (negative) value = -value;
  if (r_fg != 100U) value = value * 100 / r_fg;
  value = value * tune / 1000;
  if (value < (-2147483647LL - 1) || value > 2147483647LL) return MT6366_GAUGE_RANGE;
  *stock_units = (MT6366_GAUGE_I32)value;
  return MT6366_GAUGE_OK;
}
