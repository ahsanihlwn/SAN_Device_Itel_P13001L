/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "TouchSim.h"

#define HOLD_MS 120u /* no frames for this long while touching = resting fingers */

void MidPogoTouchInit(MID_POGO_TOUCH *T) {
  T->Touching = 0; T->Mode = MID_POGO_TOUCH_NONE; T->Held = 0;
  T->X = T->Y = T->Vx = T->Vy = 0; T->LastFrameMs = 0;
  T->Touches = T->Lifts = T->Flicks = T->Holds = 0;
}

static void Begin(MID_POGO_TOUCH *T, int Mode, unsigned NowMs) {
  if (!T->Touching) {
    T->Touching = 1; T->X = T->Y = T->Vx = T->Vy = 0; ++T->Touches;
  }
  T->Mode = Mode; T->Held = 0; T->LastFrameMs = NowMs;
}

int MidPogoTouchFrame(MID_POGO_TOUCH *T, MID_POGO_SCROLL *S, unsigned Buttons, int Dx, int Dy, int Wheel, int Pan, unsigned NowMs) {
  if (!Buttons && !Dx && !Dy && !Wheel && !Pan) {
    if (!T->Touching) return 0;              /* idle heartbeat or click release */
    if (T->Mode == MID_POGO_TOUCH_SCROLL) {
      int Before = S->Glide[0] != 0 || S->Glide[1] != 0;
      MidPogoScrollLift(S, 0, NowMs); MidPogoScrollLift(S, 1, NowMs);
      if (!Before && (S->Glide[0] || S->Glide[1])) ++T->Flicks;
    }
    T->Touching = 0; T->Mode = MID_POGO_TOUCH_NONE; T->Held = 0; ++T->Lifts;
    return 1;
  }
  if (Wheel || Pan) {
    Begin(T, MID_POGO_TOUCH_SCROLL, NowMs);
    if (Wheel) MidPogoScrollImpulse(S, 0, Wheel > 0 ? 1 : -1, NowMs);
    if (Pan) MidPogoScrollImpulse(S, 1, Pan > 0 ? 1 : -1, NowMs);
  } else if (Dx || Dy) {
    Begin(T, MID_POGO_TOUCH_MOVE, NowMs);
    T->X += Dx; T->Y += Dy;
    T->Vx += ((Dx * 256) - T->Vx) / 4;       /* EMA over about four frames */
    T->Vy += ((Dy * 256) - T->Vy) / 4;
  }
  return 0;
}

void MidPogoTouchTick(MID_POGO_TOUCH *T, unsigned NowMs) {
  if (!T->Touching) return;
  if (!T->Held && NowMs - T->LastFrameMs >= HOLD_MS) {
    T->Held = 1; ++T->Holds;
    T->Vx = T->Vy = 0;                       /* resting fingers carry no velocity */
  }
}
