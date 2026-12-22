/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MTK_BAT_BATTERY_ADC_CALIBRATION_CORE_H
#define MTK_BAT_BATTERY_ADC_CALIBRATION_CORE_H
#ifdef MTK_BAT_BATTERY_EDK2
#include <Uefi.h>
typedef UINT16 MT6366_CAL_U16;
typedef INT32 MT6366_CAL_I32;
typedef INT64 MT6366_CAL_I64;
#else
#include <stdint.h>
typedef uint16_t MT6366_CAL_U16;
typedef int32_t MT6366_CAL_I32;
typedef int64_t MT6366_CAL_I64;
#endif

/* Offline arithmetic only: no eFuse, ADC, PMIC or device access. A decoded
 * calibration is not evidence that its input words came from this tablet. */
typedef struct {
  MT6366_CAL_I32 degc, vts, slope_sign, slope;
  MT6366_CAL_I32 aux_enabled, aux_sign, aux_gain;
  MT6366_CAL_I32 bgr_enabled, low_sign, high_sign, low_gain, high_gain;
  MT6366_CAL_I32 low_code, high_code;
} MT6366_ADC_CALIBRATION;

int Mt6366AdcCalibrationDecode(const MT6366_CAL_U16 words[7], MT6366_ADC_CALIBRATION *out);
int Mt6366AdcCalibrationCalculate(const MT6366_ADC_CALIBRATION *cal,
                               MT6366_CAL_I32 battery_mv, MT6366_CAL_I32 chip_adc_mv,
                               MT6366_CAL_I32 *calibrated_mv, MT6366_CAL_I32 *chip_temp_tenths);
#endif
