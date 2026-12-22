/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatteryGaugeIo.h"

#define FG_CONTROL 0x0d0aU
#define FG_CURRENT 0x0d8aU
#define FG_LATCHED 0x8000U
#define FG_READ_PRE 0x0001U
#define FG_CLEAR 0x0008U
#define FG_POLLS 1000U

static int cleanup(const MT6366_ADC_IO *io) {
  MT6366_ADC_U16 c;
  MT6366_ADC_U32 i;
  if (io->read(io->context, FG_CONTROL, &c) != 0) return 0;
  c = (MT6366_ADC_U16)((c & ~(FG_READ_PRE | FG_CLEAR)) | FG_CLEAR);
  if (io->write(io->context, FG_CONTROL, c) != 0) return 0;
  for (i = 0; i < FG_POLLS; ++i) {
    if (io->read(io->context, FG_CONTROL, &c) != 0) return 0;
    if (!(c & FG_LATCHED)) {
      c = (MT6366_ADC_U16)(c & ~FG_CLEAR);
      if (io->write(io->context, FG_CONTROL, c) != 0) return 0;
      if (io->read(io->context, FG_CONTROL, &c) != 0) return 0;
      return (c & (FG_LATCHED | FG_READ_PRE | FG_CLEAR)) == 0;
    }
    if (i + 1U < FG_POLLS) io->delay(io->context, 100);
  }
  return 0;
}

int Mt6366GaugeReadLatched(const MT6366_ADC_IO *io, MT6366_ADC_U16 *raw) {
  MT6366_ADC_U16 c, sample = 0;
  MT6366_ADC_U32 i;
  int outcome = MTK_BAT_GIO_TIMEOUT_CLEAN;
  if (!io || !io->read || !io->write || !io->delay || !raw) return MTK_BAT_GIO_INVALID;
  if (io->read(io->context, FG_CONTROL, &c) != 0) return MTK_BAT_GIO_IO_CLEAN;
  /* Stock writes literal 1. Never discard a pre-existing control setting. */
  if (c != 0) return MTK_BAT_GIO_BUSY;
  if (io->write(io->context, FG_CONTROL, FG_READ_PRE) != 0) return MTK_BAT_GIO_UNSAFE;
  for (i = 0; i < FG_POLLS; ++i) {
    if (io->read(io->context, FG_CONTROL, &c) != 0) {
      outcome = MTK_BAT_GIO_IO_CLEAN;
      break;
    }
    if (c & FG_LATCHED) {
      if (io->read(io->context, FG_CURRENT, &sample) != 0)
        outcome = MTK_BAT_GIO_IO_CLEAN;
      else
        outcome = MTK_BAT_GIO_OK;
      break;
    }
    if (i + 1U < FG_POLLS) io->delay(io->context, 100);
  }
  if (!cleanup(io)) return MTK_BAT_GIO_UNSAFE;
  if (outcome == MTK_BAT_GIO_OK) *raw = sample;
  return outcome;
}
