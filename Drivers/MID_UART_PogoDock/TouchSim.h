/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Virtual trackpad state rebuilt from the dock's pre-digested pointer frames.
 * Measured behaviour (frame log 2026-12-08): while any finger is down frames
 * arrive continuously (about 62 Hz for motion; a faster, speed-proportional
 * rate of +/-1 codes for two-finger scroll), and every touch ends with one
 * all-zero frame. No frame means the fingers are resting or absent.
 */
#ifndef MID_POGO_TOUCH_SIM_H
#define MID_POGO_TOUCH_SIM_H
#include "ScrollSmooth.h"
#define MID_POGO_TOUCH_NONE 0
#define MID_POGO_TOUCH_MOVE 1
#define MID_POGO_TOUCH_SCROLL 2
typedef struct {
  int Touching, Mode, Held;
  long X, Y;        /* integrated pointer counts since this touch began */
  long Vx, Vy;      /* smoothed counts per frame, Q8 */
  unsigned LastFrameMs;
  unsigned long Touches, Lifts, Flicks, Holds;
} MID_POGO_TOUCH;
void MidPogoTouchInit(MID_POGO_TOUCH *T);
/* One decoded pointer frame. Wheel/Pan are the +/-1 codes (0 = none). Returns 1 for a lift marker. */
int MidPogoTouchFrame(MID_POGO_TOUCH *T, MID_POGO_SCROLL *S, unsigned Buttons, int Dx, int Dy, int Wheel, int Pan, unsigned NowMs);
/* Called every timer tick; detects resting fingers. */
void MidPogoTouchTick(MID_POGO_TOUCH *T, unsigned NowMs);
#endif
