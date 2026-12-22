/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_FOCALTECH_STATE_H
#define FT8205_FOCALTECH_STATE_H
#include "FocalTechWire.h"

#define FT8205_TOUCH_MAX_EVENTS (FT8205_TOUCH_MAX_CONTACTS * 2u)
typedef enum { FT8205_TOUCH_DOWN = 0, FT8205_TOUCH_MOVE, FT8205_TOUCH_UP } FT8205_TOUCH_CHANGE_KIND;
typedef struct { FT8205_TOUCH_CHANGE_KIND Kind; FT8205_TOUCH_CONTACT Contact; } FT8205_TOUCH_STATE_EVENT;
typedef struct { uint8_t Count; FT8205_TOUCH_STATE_EVENT Events[FT8205_TOUCH_MAX_EVENTS]; } FT8205_TOUCH_CHANGES;
typedef struct { uint16_t ActiveMask; FT8205_TOUCH_CONTACT Last[FT8205_TOUCH_MAX_CONTACTS]; } FT8205_TOUCH_STATE;

/* Initialize State to zero, then apply only complete decoded finger frames.
 * Coordinates are
 * raw; no calibration, pen decoding or HID descriptor is implied. A contact
 * missing from a complete valid frame is released, matching the stock driver's
 * slot reconciliation. Invalid input leaves both State and Changes untouched.
 * State, Frame and Changes must point to non-overlapping objects.
 * Callers must not pass partial, failed-CRC, unsupported, or pen packets here.
 * Decoder success alone is not proof of a full transport transaction: the
 * caller must enforce its independently established complete payload length.
 */
FT8205_TOUCH_RESULT FocalTechTouchApplyFrame(FT8205_TOUCH_STATE *State,
                                   const FT8205_TOUCH_FRAME *Frame,
                                   FT8205_TOUCH_CHANGES *Changes);
#endif
