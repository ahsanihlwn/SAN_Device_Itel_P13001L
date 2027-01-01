/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_CDC_HANDOFF_H
#define P13001L_USB_CDC_HANDOFF_H

typedef struct {
 void *context;
 /* pause failure has no side effects; all other failures may be partial. */
 int (*pause)(void *);
 int (*detach)(void *);
 /* Must independently prove the host is stopped and source is electrically
  * safe for device mode, with exclusive ownership throughout reinitialization. */
 int (*safe_to_restore)(void *);
 int (*reinitialize)(void *);
 int (*resume)(void *);
} P13_CDC_HANDOFF_IO;
typedef enum { P13_CDC_HANDOFF_UNINITIALIZED, P13_CDC_HANDOFF_IDLE,
 P13_CDC_HANDOFF_DETACHED, P13_CDC_HANDOFF_QUARANTINED } P13_CDC_HANDOFF_STATE;
typedef struct {P13_CDC_HANDOFF_IO io;P13_CDC_HANDOFF_STATE state;} P13_CDC_HANDOFF;
/* Call at application level and serialize all operations. Quarantine means
 * callers must retain this object and recover independently, not resume CDC. */
int P13CdcHandoffInit(P13_CDC_HANDOFF *,const P13_CDC_HANDOFF_IO *);
int P13CdcHandoffAcquire(P13_CDC_HANDOFF *);
int P13CdcHandoffRestore(P13_CDC_HANDOFF *);
#endif
