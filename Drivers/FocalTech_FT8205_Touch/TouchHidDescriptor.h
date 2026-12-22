/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_TOUCH_HID_DESCRIPTOR_H
#define FT8205_TOUCH_HID_DESCRIPTOR_H
#include <stddef.h>
#include <stdint.h>
#define FT8205_TOUCH_HID_DESCRIPTOR_MAX 2048u
/* Physical sizes are tenths of millimeters. Caller must supply verified
 * values and coordinate mapping; no dimensions are assumed here. */
int FocalTechTouchHidDescriptor(uint16_t max_x,uint16_t max_y,
 uint16_t physical_x_tenth_mm,uint16_t physical_y_tenth_mm,
 uint8_t *out,size_t capacity,size_t *written);
#endif
