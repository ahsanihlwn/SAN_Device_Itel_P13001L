/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_TOUCH_HID_FRAME_H
#define FT8205_TOUCH_HID_FRAME_H
#include <stdint.h>
#include "Core/FocalTechState.h"
/* Experimental payload format: report ID, ten (tip, id, X16, Y16) slots,
 * then contact count. A matching validated HID descriptor is still required.
 * Coordinates remain raw; caller must provide verified limits and mapping. */
#define FT8205_HID_REPORT_BYTES (1u + FT8205_TOUCH_MAX_CONTACTS * 6u + 1u)
typedef struct { uint8_t Count; uint8_t Report[2][FT8205_HID_REPORT_BYTES]; } FT8205_HID_FRAMES;
/* Up records count as reported contacts. When arrivals and departures happen
 * together, emit the old set with ups followed by the new active set. Output
 * remains unchanged on failure. Inputs and output must not overlap. */
int FocalTechTouchHidPrepare(const FT8205_TOUCH_STATE *Before,const FT8205_TOUCH_STATE *After,
                       uint16_t MaxX,uint16_t MaxY,FT8205_HID_FRAMES *Out);
#endif
