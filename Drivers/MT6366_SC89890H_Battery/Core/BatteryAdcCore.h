/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_BATTERY_ADC_CORE_H
#define MT6789_BATTERY_ADC_CORE_H

#ifdef MTK_BAT_BATTERY_EDK2
#include <Uefi.h>
typedef UINT16 MT6366_ADC_U16;
typedef UINT32 MT6366_ADC_U32;
#else
#include <stdint.h>
typedef uint16_t MT6366_ADC_U16;
typedef uint32_t MT6366_ADC_U32;
#endif

/* PMIC register operations are supplied by the caller. The caller must
 * validate the board and serialize access before invoking this function. */
typedef int (*MT6366_ADC_READ)(void *context, MT6366_ADC_U16 reg, MT6366_ADC_U16 *value);
typedef int (*MT6366_ADC_WRITE)(void *context, MT6366_ADC_U16 reg, MT6366_ADC_U16 value);
typedef void (*MT6366_ADC_DELAY)(void *context, MT6366_ADC_U32 microseconds);

typedef struct {
  MT6366_ADC_READ read;
  MT6366_ADC_WRITE write;
  MT6366_ADC_DELAY delay;
  void *context;
} MT6366_ADC_IO;

enum { MT6366_ADC_OK = 0, MT6366_ADC_INVALID = -1, MT6366_ADC_IO_ERROR = -2,
       MT6366_ADC_TIMEOUT = -3 };

/* Reads an uncalibrated BATADC estimate in mV, not percentage. On failure,
 * outputs are unchanged. This function requests a hardware conversion and
 * therefore is not a passive register read. */
int Mtk6366BatteryAdcMeasure(const MT6366_ADC_IO *io, MT6366_ADC_U16 *raw,
                         MT6366_ADC_U32 *millivolts);

#endif
