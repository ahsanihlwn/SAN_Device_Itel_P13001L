/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_FOCALTECH_PEN_H
#define FT8205_FOCALTECH_PEN_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
 uint32_t X,Y;uint16_t Pressure,Azimuth;int16_t TiltX,TiltY;
 uint8_t Tip,Button1,Button2,Flag5,Tool;
} FT8205_TOUCH_PEN_DATA;
/* Decode the stock protocol-B fields only. No orientation, HID policy,
 * palm rejection, device-specific pen mode or hardware success is implied.
 * On failure Out remains unchanged. */
int FocalTechTouchDecodePen(const uint8_t *payload,size_t length,FT8205_TOUCH_PEN_DATA *out);
#endif
