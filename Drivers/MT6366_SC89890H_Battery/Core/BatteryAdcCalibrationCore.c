/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryAdcCalibrationCore.h"

int Mt6366AdcCalibrationDecode(const MT6366_CAL_U16 w[7], MT6366_ADC_CALIBRATION *c) {
  if (!w || !c) return -1;
  if (w[0] & 0x100U) {
    c->degc = w[0] & 63U;
    if (c->degc < 38 || c->degc > 60) c->degc = 53;
    c->vts = w[1] & 4095U;
    c->slope_sign = (w[2] >> 8) & 1U;
    c->slope = w[2] & 63U;
  } else {
    c->degc = 50; c->vts = 1600; c->slope_sign = 0; c->slope = 0;
  }
  if (w[3] & 4U) {
    c->aux_enabled = (w[3] >> 6) & 1U;
    c->aux_sign = (w[3] >> 3) & 1U;
    c->aux_gain = (w[3] >> 8) & 255U;
  } else {
    c->aux_enabled = 1; c->aux_sign = 0; c->aux_gain = 106;
  }
  c->bgr_enabled = (w[3] >> 7) & 1U;
  c->low_sign = (w[3] >> 4) & 1U;
  c->high_sign = (w[3] >> 5) & 1U;
  c->low_gain = (w[4] >> 9) & 127U;
  c->high_gain = (w[5] >> 9) & 127U;
  c->low_code = (w[6] >> 10) & 7U;
  c->high_code = (w[6] >> 13) & 7U;
  return 0;
}

static int valid(const MT6366_ADC_CALIBRATION *c) {
  return c && c->degc >= 38 && c->degc <= 60 && c->vts >= 0 && c->vts <= 4095 &&
    c->slope_sign >= 0 && c->slope_sign <= 1 && c->slope >= 0 && c->slope <= 63 &&
    c->aux_enabled >= 0 && c->aux_enabled <= 1 && c->aux_sign >= 0 && c->aux_sign <= 1 &&
    c->aux_gain >= 0 && c->aux_gain <= 255 && c->bgr_enabled >= 0 && c->bgr_enabled <= 1 &&
    c->low_sign >= 0 && c->low_sign <= 1 && c->high_sign >= 0 && c->high_sign <= 1 &&
    c->low_gain >= 0 && c->low_gain <= 127 && c->high_gain >= 0 && c->high_gain <= 127 &&
    c->low_code >= 0 && c->low_code <= 7 && c->high_code >= 0 && c->high_code <= 7;
}

int Mt6366AdcCalibrationCalculate(const MT6366_ADC_CALIBRATION *c, MT6366_CAL_I32 battery,
                               MT6366_CAL_I32 chip, MT6366_CAL_I32 *mv, MT6366_CAL_I32 *temp_out) {
  MT6366_CAL_I32 temp, low, high, denominator;
  MT6366_CAL_I64 value, delta;
  if (!valid(c) || !mv || !temp_out || mv == temp_out || battery < 0 || battery > 5399 ||
      chip < 0 || chip > 1800) return -1;
  denominator = 1681 + (c->slope_sign ? -10 : 10) * c->slope;
  temp = c->degc * 5 - (chip - c->vts * 1800 / 4096) * 10000 / denominator;
  value = (MT6366_CAL_I64)battery * 10;
  if (c->aux_enabled) {
    delta = value * (temp - 250) * (317220LL + 11960LL * c->aux_gain) / 255 / 1000000000;
    value += c->aux_sign ? -delta : delta;
  }
  low = -100 + c->low_code * 25; high = 600 + c->high_code * 25;
  if (c->bgr_enabled && temp < low) {
    delta = value * (temp - low) * (127 + 8LL * c->low_gain) / 127000000;
    value += c->low_sign ? -delta : delta;
  } else if (c->bgr_enabled && temp > high) {
    delta = value * (temp - high) * (127 + 8LL * c->high_gain) / 127000000;
    value += c->high_sign ? delta : -delta;
  }
  value = (value + (value >= 0 ? 5 : -5)) / 10;
  if (value < (-2147483647LL - 1) || value > 2147483647LL) return -1;
  *mv = (MT6366_CAL_I32)value; *temp_out = temp;
  return 0;
}
