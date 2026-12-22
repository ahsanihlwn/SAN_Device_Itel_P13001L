/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MTK_BAT_BATTERY_CHIP_ADC_CORE_H
#define MTK_BAT_BATTERY_CHIP_ADC_CORE_H
#include "BatteryAdcCore.h"

/* Request one CHIP_TEMP conversion with stock-described PMIC registers.
 * Output is ADC input millivolts, not degrees C, battery SOC or a calibrated
 * battery voltage. On failure both outputs remain untouched. */
int Mtk6366ChipAdcMeasure(const MT6366_ADC_IO *io, MT6366_ADC_U16 *raw, MT6366_ADC_U32 *mv);
#endif
