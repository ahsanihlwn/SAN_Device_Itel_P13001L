/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_TOUCH_STATUS_H
#define FT8205_TOUCH_STATUS_H
#include <stdint.h>
#define FT8205_TOUCH_IOCTL_STATUS CTL_CODE(FILE_DEVICE_UNKNOWN,0x921,METHOD_BUFFERED,FILE_READ_DATA)
typedef struct {
 uint32_t Size,Version,Running,Transfers,Frames,Idle,Recovery,Invalid;
 uint32_t Submits,SubmitFailures,LastParse,LastSpi,LastActiveMask,LastX,LastY,StopReason,PenFrames;
 uint8_t LastPenPrefix[16];
 uint32_t PenSubmits,PenSubmitFailures,PenInvalid;
} FT8205_TOUCH_STATUS;
#endif
