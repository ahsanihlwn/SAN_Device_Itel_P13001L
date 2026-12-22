/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryCoulombIo.h"
#define FG_CONTROL 0x0d0aU
#define FG_CAR_LOW 0x0d14U
#define FG_CAR_HIGH 0x0d16U
#define FG_LATCHED 0x8000U
#define FG_PRE 0x0001U
#define FG_CLEAR 0x0008U
#define FG_POLLS 1000U

static int cleanup(const MT6366_ADC_IO *io) {
  MT6366_ADC_U16 c; MT6366_ADC_U32 i;
  if (io->read(io->context, FG_CONTROL, &c) != 0) return 0;
  c = (MT6366_ADC_U16)((c & ~(FG_PRE | FG_CLEAR)) | FG_CLEAR);
  if (io->write(io->context, FG_CONTROL, c) != 0) return 0;
  for (i = 0; i < FG_POLLS; ++i) {
    if (io->read(io->context, FG_CONTROL, &c) != 0) return 0;
    if (!(c & FG_LATCHED)) {
      c = (MT6366_ADC_U16)(c & ~FG_CLEAR);
      if (io->write(io->context, FG_CONTROL, c) != 0) return 0;
      if (io->read(io->context, FG_CONTROL, &c) != 0) return 0;
      return (c & (FG_LATCHED | FG_PRE | FG_CLEAR)) == 0;
    }
    if (i + 1U < FG_POLLS) io->delay(io->context, 100);
  }
  return 0;
}

int Mt6366GaugeReadCoulombLatched(const MT6366_ADC_IO *io, MT6366_ADC_U16 *low,
                               MT6366_ADC_U16 *high) {
  MT6366_ADC_U16 c, l = 0, h = 0; MT6366_ADC_U32 i;
  int outcome = MTK_BAT_GIO_TIMEOUT_CLEAN;
  if (!io || !io->read || !io->write || !io->delay || !low || !high || low == high)
    return MTK_BAT_GIO_INVALID;
  if (io->read(io->context, FG_CONTROL, &c) != 0) return MTK_BAT_GIO_IO_CLEAN;
  if (c != 0) return MTK_BAT_GIO_BUSY;
  if (io->write(io->context, FG_CONTROL, FG_PRE) != 0) return MTK_BAT_GIO_UNSAFE;
  for (i = 0; i < FG_POLLS; ++i) {
    if (io->read(io->context, FG_CONTROL, &c) != 0) { outcome = MTK_BAT_GIO_IO_CLEAN; break; }
    if (c & FG_LATCHED) {
      if (io->read(io->context, FG_CAR_LOW, &l) != 0 ||
          io->read(io->context, FG_CAR_HIGH, &h) != 0) outcome = MTK_BAT_GIO_IO_CLEAN;
      else outcome = MTK_BAT_GIO_OK;
      break;
    }
    if (i + 1U < FG_POLLS) io->delay(io->context, 100);
  }
  if (!cleanup(io)) return MTK_BAT_GIO_UNSAFE;
  if (outcome == MTK_BAT_GIO_OK) { *low = l; *high = h; }
  return outcome;
}
