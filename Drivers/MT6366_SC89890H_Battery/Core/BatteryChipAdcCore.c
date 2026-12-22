/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryChipAdcCore.h"

int Mtk6366ChipAdcMeasure(const MT6366_ADC_IO *io, MT6366_ADC_U16 *raw, MT6366_ADC_U32 *mv) {
  MT6366_ADC_U16 value; MT6366_ADC_U32 i, sample;
  if (!io || !io->read || !io->write || !io->delay || !raw || !mv)
    return MT6366_ADC_INVALID;
  /* Stock CHIP_TEMP descriptor: request register 0x1108, bit 4, and data
   * 0x1090. DT omits avg-num: reference driver's default is 8 samples. */
  if (io->write(io->context, 0x1108U, 0x0010U) != 0) return MT6366_ADC_IO_ERROR;
  io->delay(io->context, 80U);
  for (i = 0; i < 321U; ++i) {
    if (io->read(io->context, 0x1090U, &value) != 0) return MT6366_ADC_IO_ERROR;
    if (value & 0x8000U) {
      sample = value & 0x0fffU;
      *raw = (MT6366_ADC_U16)sample;
      *mv = (sample * 1800U) >> 12;
      return MT6366_ADC_OK;
    }
    if (i + 1U < 321U) io->delay(io->context, 100U);
  }
  return MT6366_ADC_TIMEOUT;
}
