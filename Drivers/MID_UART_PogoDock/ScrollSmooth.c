/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "ScrollSmooth.h"

#define VELOCITY_WINDOW 100u   /* ms of history used for the release velocity */
#define MIN_WINDOW 40u         /* ms; avoids over-estimating from a very short stroke */
#define LIFT_MAX_IDLE 75u      /* ms: firmware lift frame lags 16-51 ms; older means finger stopped */
#define STROKE_GAP 300u        /* ms of silence starts a new stroke */
#define DEFAULT_FRICTION 65274u /* 0.996 per ms, crisp deceleration without runaway coast */
#define MIN_FLICK_PER_SEC 65u  /* slow/steady drags (15-55 codes/s) never fling on lift */
#define STOP_Q16 768           /* below 3/256 unit per ms the fling is over */
#define MAX_DT 100u            /* ms; bounds work after a long scheduling gap */
#define RATE_EVENTS 5u         /* events used for the instantaneous rate estimate */
#define RATE_MAX_AGE 150u      /* ms; older events do not describe the current speed */
#define MIN_SPACING 9u         /* ms; floor for back-to-back codes inside one poll */

/* Scroll acceleration tuned to measured captures:
 * slow/medium drags (<=28 codes/s) stay 1:1 (1/8 notch/code); fast A->B swipes
 * (80-125 codes/s) scale up to 6.5x. */
static const unsigned CurveHz[] = {28, 50, 75, 100, 125};
static const unsigned CurveGain[] = {256, 352, 640, 1152, 1664};
#define CURVE_POINTS 5u

static unsigned GainQ8(unsigned Hz) {
  unsigned I;
  if (Hz <= CurveHz[0]) return CurveGain[0];
  for (I = 1; I < CURVE_POINTS; ++I) {
    if (Hz <= CurveHz[I]) {
      return CurveGain[I - 1] + (CurveGain[I] - CurveGain[I - 1]) * (Hz - CurveHz[I - 1]) / (CurveHz[I] - CurveHz[I - 1]);
    }
  }
  return CurveGain[CURVE_POINTS - 1];
}

static long StepQ16(const MID_POGO_SCROLL *S, int Axis) {
  /* Without a multiplier one unit is a whole notch, so each event is one unit. */
  if (S->Multiplier[Axis] <= 1) return 65536L;
  return (long)(S->Multiplier[Axis] * 65536u / S->EventsPerNotch);
}

void MidPogoScrollInit(MID_POGO_SCROLL *S, unsigned EventsPerNotch, unsigned FrictionQ16) {
  int I;
  unsigned J;
  for (I = 0; I < MID_POGO_SCROLL_AXES; ++I) {
    S->Pending[I] = 0; S->Frac[I] = 0; S->Glide[I] = 0; S->LastDir[I] = 0;
    S->LastTick[I] = 0; S->LastEvent[I] = 0; S->StrokeStart[I] = 0; S->HistCount[I] = 0;
    for (J = 0; J < MID_POGO_SCROLL_HIST; ++J) S->Hist[I][J] = 0;
    S->Multiplier[I] = 1; /* coarse until Windows sets the multiplier */
    S->Rate[I] = 0;
    for (J = 0; J < MID_POGO_SCROLL_HIST; ++J) S->HistStep[I][J] = 0;
  }
  S->EventsPerNotch = EventsPerNotch ? (EventsPerNotch > 64 ? 64 : EventsPerNotch) : 8;
  S->FrictionQ16 = (FrictionQ16 && FrictionQ16 < 65536u) ? FrictionQ16 : DEFAULT_FRICTION;
}

void MidPogoScrollSetResolution(MID_POGO_SCROLL *S, int Axis, unsigned FeatureValue) {
  if (Axis < 0 || Axis >= MID_POGO_SCROLL_AXES) return;
  if (FeatureValue > 119) FeatureValue = 119;
  S->Multiplier[Axis] = FeatureValue + 1;
}

void MidPogoScrollImpulse(MID_POGO_SCROLL *S, int Axis, int Direction, unsigned NowMs) {
  if (Axis < 0 || Axis >= MID_POGO_SCROLL_AXES) return;
  if (Direction != 1 && Direction != -1) return;
  /* Reversal, or a long silence, starts a new stroke with a clean history. */
  if (Direction != S->LastDir[Axis] || S->HistCount[Axis] == 0 || NowMs - S->LastEvent[Axis] > STROKE_GAP) {
    S->HistCount[Axis] = 0;
    S->StrokeStart[Axis] = NowMs;
  }
  S->LastDir[Axis] = Direction;
  S->Glide[Axis] = 0; /* touching the surface stops a fling */
  S->LastEvent[Axis] = NowMs;
  {
    unsigned Slot = S->HistCount[Axis] % MID_POGO_SCROLL_HIST, Used = 1, K;
    unsigned Oldest = NowMs, Hz = 0;
    long Step = StepQ16(S, Axis);
    S->Hist[Axis][Slot] = NowMs;
    /* Rate over the newest few events, ignoring anything too old to describe the current speed. */
    for (K = 1; K < RATE_EVENTS && K <= S->HistCount[Axis]; ++K) {
      unsigned T = S->Hist[Axis][(S->HistCount[Axis] - K) % MID_POGO_SCROLL_HIST];
      if (NowMs - T > RATE_MAX_AGE) break;
      Oldest = T; ++Used;
    }
    if (Used >= 3 && S->Multiplier[Axis] > 1) {   /* 3 events filter out 2-frame slow-scroll jitter */
      unsigned Span = NowMs - Oldest;
      if (Span < MIN_SPACING * (Used - 1)) Span = MIN_SPACING * (Used - 1);
      Hz = (Used - 1) * 1000u / Span;
    }
    S->Rate[Axis] = Hz;
    Step = (long)(((long long)Step * GainQ8(Hz)) >> 8);
    S->HistStep[Axis][Slot] = Step;
    ++S->HistCount[Axis];
    S->Pending[Axis] += Direction * Step;
  }
}

void MidPogoScrollLift(MID_POGO_SCROLL *S, int Axis, unsigned NowMs) {
  unsigned Count, I, N = 0, Window, EndMs;
  long Moved = 0;
  if (Axis < 0 || Axis >= MID_POGO_SCROLL_AXES) return;
  if (S->Multiplier[Axis] <= 1 || S->LastDir[Axis] == 0 || S->HistCount[Axis] == 0) return;
  if (NowMs - S->LastEvent[Axis] > LIFT_MAX_IDLE) { S->HistCount[Axis] = 0; return; } /* finger had stopped */
  EndMs = S->LastEvent[Axis];
  Count = S->HistCount[Axis] < MID_POGO_SCROLL_HIST ? S->HistCount[Axis] : MID_POGO_SCROLL_HIST;
  for (I = 0; I < Count; ++I) if (EndMs - S->Hist[Axis][I] <= VELOCITY_WINDOW) { ++N; Moved += S->HistStep[Axis][I]; }
  Window = EndMs - S->StrokeStart[Axis] + 1;
  if (Window < MIN_WINDOW) Window = MIN_WINDOW;
  if (Window > VELOCITY_WINDOW) Window = VELOCITY_WINDOW;
  if (N * 1000u < MIN_FLICK_PER_SEC * Window) { S->HistCount[Axis] = 0; return; } /* too slow to fling */
  S->Glide[Axis] = S->LastDir[Axis] * (Moved / (long)Window); /* Q16 units per ms: the displacement actually delivered */
  S->HistCount[Axis] = 0;
}

int MidPogoScrollTick(MID_POGO_SCROLL *S, int Axis, unsigned NowMs) {
  long Emit, Out, G, A;
  unsigned Dt, I;
  if (Axis < 0 || Axis >= MID_POGO_SCROLL_AXES) return 0;
  Dt = NowMs - S->LastTick[Axis];
  if (Dt > MAX_DT) Dt = MAX_DT;
  S->LastTick[Axis] = NowMs;
  Emit = S->Pending[Axis];
  S->Pending[Axis] = 0;
  G = S->Glide[Axis];
  if (G && Dt) {
    A = G < 0 ? -G : G;
    for (I = 0; I < Dt; ++I) {          /* integrate velocity under per-millisecond friction */
      Emit += G < 0 ? -A : A;
      {
        long Next = (long)(((unsigned long long)A * S->FrictionQ16) >> 16);
        if (Next >= A) Next = A - 1;    /* guarantee decay */
        A = Next;
      }
      if (A < STOP_Q16) { A = 0; break; }
    }
    S->Glide[Axis] = G < 0 ? -A : A;
  }
  S->Frac[Axis] += Emit;
  Out = S->Frac[Axis] / 65536;
  if (Out > 127) Out = 127;
  if (Out < -127) Out = -127;
  S->Frac[Axis] -= Out * 65536;
  return (int)Out;
}

int MidPogoScrollBusy(const MID_POGO_SCROLL *S) {
  int I;
  for (I = 0; I < MID_POGO_SCROLL_AXES; ++I)
    if (S->Pending[I] || S->Glide[I] || S->Frac[I] >= 65536 || S->Frac[I] <= -65536) return 1;
  return 0;
}
