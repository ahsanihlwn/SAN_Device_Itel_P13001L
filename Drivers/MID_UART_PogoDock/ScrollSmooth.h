/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Touch-screen style scrolling for firmware that sends one +/-1 code per
 * finger-travel quantum (about 15 Hz when slow, over 100 Hz when fast).
 * Everything is driven by real time in milliseconds: the driver timer only
 * fires about every 15.6 ms on Windows, so tick counts are not a clock.
 *   - Finger down: content follows the finger one quantum per code at slow speed.
 *     The firmware reports at most about 60-100 codes per second whatever the
 *     finger speed, so above about 20 per second the step grows with the measured
 *     rate (a scroll acceleration curve) to make fast swipes actually fast.
 *   - Release: fling velocity comes from the last 100 ms of events.
 *   - A pause of about 60 ms before release means the finger stopped: no fling.
 *   - Fling decays like a real scroller (0.998 per millisecond).
 */
#ifndef MID_POGO_SCROLL_SMOOTH_H
#define MID_POGO_SCROLL_SMOOTH_H
#define MID_POGO_SCROLL_AXES 2 /* 0 = wheel, 1 = AC pan */
#define MID_POGO_SCROLL_HIST 32
typedef struct {
  long Pending[MID_POGO_SCROLL_AXES]; /* step queued for the next tick, Q16 units */
  long Frac[MID_POGO_SCROLL_AXES];    /* sub-unit remainder, Q16 */
  long Glide[MID_POGO_SCROLL_AXES];   /* fling velocity, Q16 units per millisecond */
  int LastDir[MID_POGO_SCROLL_AXES];
  unsigned LastTick[MID_POGO_SCROLL_AXES];   /* ms of the previous tick */
  unsigned LastEvent[MID_POGO_SCROLL_AXES];  /* ms of the newest event */
  unsigned StrokeStart[MID_POGO_SCROLL_AXES];/* ms of the first event of this stroke */
  unsigned HistCount[MID_POGO_SCROLL_AXES];
  unsigned Hist[MID_POGO_SCROLL_AXES][MID_POGO_SCROLL_HIST]; /* ms of recent events */
  long HistStep[MID_POGO_SCROLL_AXES][MID_POGO_SCROLL_HIST]; /* Q16 distance each event moved */
  unsigned Rate[MID_POGO_SCROLL_AXES];       /* last estimated event rate, per second */
  unsigned Multiplier[MID_POGO_SCROLL_AXES]; /* units per notch, 1..120 */
  unsigned EventsPerNotch;       /* quanta that make one notch */
  unsigned FrictionQ16;          /* fling velocity multiplier per millisecond, Q16 */
} MID_POGO_SCROLL;
/* FrictionQ16 0 selects 0.998 per millisecond. EventsPerNotch 0 selects 8. */
void MidPogoScrollInit(MID_POGO_SCROLL *S, unsigned EventsPerNotch, unsigned FrictionQ16);
/* Feature byte 0..119 -> multiplier 1..120. Out-of-range is clamped. */
void MidPogoScrollSetResolution(MID_POGO_SCROLL *S, int Axis, unsigned FeatureValue);
/* Direction is +1 or -1; other values are ignored. */
void MidPogoScrollImpulse(MID_POGO_SCROLL *S, int Axis, int Direction, unsigned NowMs);
/* Advance to NowMs. Returns the signed 8-bit report value for the axis. */
int MidPogoScrollTick(MID_POGO_SCROLL *S, int Axis, unsigned NowMs);
/* Finger lifted: start a fling from the last 100 ms if the finger was still moving. */
void MidPogoScrollLift(MID_POGO_SCROLL *S, int Axis, unsigned NowMs);
int MidPogoScrollBusy(const MID_POGO_SCROLL *S);
#endif
