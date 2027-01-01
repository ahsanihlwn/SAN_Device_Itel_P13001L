/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "UsbCdcHandoff.h"
int P13CdcHandoffInit(P13_CDC_HANDOFF*s,const P13_CDC_HANDOFF_IO*io){
 if(!s||!io||s->state!=P13_CDC_HANDOFF_UNINITIALIZED||!io->pause||!io->detach||
    !io->safe_to_restore||!io->reinitialize||!io->resume)return 0;
 s->io=*io;s->state=P13_CDC_HANDOFF_IDLE;return 1;
}
int P13CdcHandoffAcquire(P13_CDC_HANDOFF*s){
 if(!s||s->state!=P13_CDC_HANDOFF_IDLE)return 0;
 if(s->io.pause(s->io.context))return 0;
 s->state=P13_CDC_HANDOFF_QUARANTINED;
 if(s->io.detach(s->io.context))return 0;
 s->state=P13_CDC_HANDOFF_DETACHED;return 1;
}
int P13CdcHandoffRestore(P13_CDC_HANDOFF*s){
 if(!s||s->state!=P13_CDC_HANDOFF_DETACHED||s->io.safe_to_restore(s->io.context)!=1)return 0;
 s->state=P13_CDC_HANDOFF_QUARANTINED;
 if(s->io.reinitialize(s->io.context)||s->io.safe_to_restore(s->io.context)!=1||
    s->io.resume(s->io.context)){
  /* Device initialization may already have reconnected the pull-up. The
   * callback must refuse register access if ownership is no longer safe. */
  (void)s->io.detach(s->io.context);return 0;
 }
 s->state=P13_CDC_HANDOFF_IDLE;return 1;
}
