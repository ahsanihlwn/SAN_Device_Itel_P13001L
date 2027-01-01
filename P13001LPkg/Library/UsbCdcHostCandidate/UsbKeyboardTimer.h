/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_KEYBOARD_TIMER_H
#define P13001L_USB_KEYBOARD_TIMER_H
#include <Uefi.h>
typedef struct {
 VOID *Context;
 UINT64 (*NowMs)(VOID *);
 /* All callbacks execute at TPL_CALLBACK or higher, and must be nonblocking. */
 int (*GuardReady)(VOID *);
 int (*SourceOff)(VOID *); /* 1 only after independent source-off observation */
 EFI_STATUS (*Tick)(VOID *,UINT64);
 VOID (*EmergencyOff)(VOID *);
} P13_KEYBOARD_TIMER_IO;
typedef struct {
 P13_KEYBOARD_TIMER_IO Io;
 EFI_EVENT Periodic,ExitEvent;
 UINT64 LastMs;
 BOOLEAN Started,Running,Fault,Exited;
} P13_KEYBOARD_TIMER;
/* Experimental scheduler only. The caller must prove an independent source
 * cutoff for CPU or I2C hangs; callbacks and timer events cannot provide that
 * guarantee. Start/Stop are serialized at TPL_APPLICATION, and the object and
 * callback context remain valid until Stop or ExitBootServices. Stop requires
 * a confirmed source-off observation; otherwise it trips emergency shutdown. */
EFI_STATUS P13KeyboardTimerStart(P13_KEYBOARD_TIMER *,CONST P13_KEYBOARD_TIMER_IO *);
/* Quiesce pauses callbacks before host teardown, while the independently
 * proven cutoff remains active. Caller must promptly stop host/source, then
 * call Stop only once source-off has been observed. */
EFI_STATUS P13KeyboardTimerQuiesce(P13_KEYBOARD_TIMER *);
EFI_STATUS P13KeyboardTimerStop(P13_KEYBOARD_TIMER *);
#endif
