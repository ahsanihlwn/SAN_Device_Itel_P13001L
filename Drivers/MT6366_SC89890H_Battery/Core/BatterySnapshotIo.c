/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BatterySnapshotIo.h"
/* These offsets and bit operations are shared with the previously tested
 * BatteryGaugeIo and BatteryCoulombIo prototypes; no new registers. */
enum { CTRL=0x0d0a, CURRENT=0x0d8a, CAR_LOW=0x0d14, CAR_HIGH=0x0d16,
       LATCHED=0x8000, PRE=1, CLEAR=8, POLLS=1000 };
static int cleanup(const MT6366_ADC_IO *io) {
  MT6366_ADC_U16 c; MT6366_ADC_U32 i;
  if (io->read(io->context,CTRL,&c)!=0) return 0;
  c=(MT6366_ADC_U16)((c & ~(PRE|CLEAR)) | CLEAR);
  if (io->write(io->context,CTRL,c)!=0) return 0;
  for (i=0;i<POLLS;++i) {
    if (io->read(io->context,CTRL,&c)!=0) return 0;
    if (!(c & LATCHED)) {
      c=(MT6366_ADC_U16)(c & ~CLEAR);
      if (io->write(io->context,CTRL,c)!=0 || io->read(io->context,CTRL,&c)!=0) return 0;
      return (c & (LATCHED|PRE|CLEAR))==0;
    }
    if (i+1U<POLLS) io->delay(io->context,100);
  }
  return 0;
}
int Mt6366GaugeReadSnapshotLatched(const MT6366_ADC_IO *io, MT6366_GAUGE_SNAPSHOT *out) {
  MT6366_GAUGE_SNAPSHOT s; MT6366_ADC_U16 c; MT6366_ADC_U32 i; int result=MTK_BAT_GIO_TIMEOUT_CLEAN;
  if (!io || !io->read || !io->write || !io->delay || !out) return MTK_BAT_GIO_INVALID;
  if (io->read(io->context,CTRL,&c)!=0) return MTK_BAT_GIO_IO_CLEAN;
  if (c!=0) return MTK_BAT_GIO_BUSY;
  if (io->write(io->context,CTRL,PRE)!=0) return MTK_BAT_GIO_UNSAFE;
  for (i=0;i<POLLS;++i) {
    if (io->read(io->context,CTRL,&c)!=0) { result=MTK_BAT_GIO_IO_CLEAN; break; }
    if (c & LATCHED) {
      if (io->read(io->context,CURRENT,&s.current)!=0 ||
          io->read(io->context,CAR_LOW,&s.car_low)!=0 ||
          io->read(io->context,CAR_HIGH,&s.car_high)!=0) result=MTK_BAT_GIO_IO_CLEAN;
      else result=MTK_BAT_GIO_OK;
      break;
    }
    if (i+1U<POLLS) io->delay(io->context,100);
  }
  if (!cleanup(io)) return MTK_BAT_GIO_UNSAFE;
  if (result==MTK_BAT_GIO_OK) *out=s;
  return result;
}
