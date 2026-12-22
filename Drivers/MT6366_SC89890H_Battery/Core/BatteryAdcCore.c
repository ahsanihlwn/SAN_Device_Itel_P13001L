/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryAdcCore.h"

/* PMIC register offsets from the supplied MT6358 reference header and BATADC
 * mapping. These are not SoC MMIO addresses. */
#define BATADC_REQUEST 0x1108U
#define BATADC_OUTPUT  0x1088U
#define BATADC_READY   0x8000U
#define BATADC_MASK    0x7fffU
#define BATADC_POLLS   321U

int Mtk6366BatteryAdcMeasure(const MT6366_ADC_IO *io, MT6366_ADC_U16 *raw,
                        MT6366_ADC_U32 *millivolts) {
  MT6366_ADC_U16 value;
  MT6366_ADC_U32 i, sample;
  if (!io || !io->read || !io->write || !io->delay || !raw || !millivolts)
    return MT6366_ADC_INVALID;
  if (io->write(io->context, BATADC_REQUEST, 1) != 0)
    return MT6366_ADC_IO_ERROR;
  /* The stock DT requests an average of 128 and the stock code uses 10 us
   * per sample. Wait before polling and keep every wait bounded. */
  io->delay(io->context, 1280);
  for (i = 0; i < BATADC_POLLS; ++i) {
    if (io->read(io->context, BATADC_OUTPUT, &value) != 0)
      return MT6366_ADC_IO_ERROR;
    if (value & BATADC_READY) {
      sample = value & BATADC_MASK;
      *raw = (MT6366_ADC_U16)sample;
      *millivolts = (sample * 3U * 1800U) >> 15;
      return MT6366_ADC_OK;
    }
    if (i + 1U < BATADC_POLLS) io->delay(io->context, 100);
  }
  return MT6366_ADC_TIMEOUT;
}
