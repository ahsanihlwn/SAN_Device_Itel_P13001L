/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "UsbHostWaitCdcOwner.h"
static int cutoff(void *v){P13_WAIT_CDC_OWNER *s=v;return s&&s->Initialized&&!s->Fault?s->Board.CutoffReady(s->Board.Context):0;}
static int local(void *v){P13_WAIT_CDC_OWNER *s=v;return s&&s->Initialized?s->Board.LocalSourceOff(s->Board.Context):0;}
static int detach(void *v){P13_WAIT_CDC_OWNER *s=v;
 if(!s||!s->Initialized||s->Fault||s->Detached)return -1;
 if(EFI_ERROR(s->Handoff->Acquire())){s->Fault=TRUE;return -1;}
 s->Detached=TRUE;return 0;
}
static int prepare(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized&&s->Detached&&!s->Fault?s->Board.PrepareWait(s->Board.Context):-1;}
static int poll(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized&&s->Detached&&!s->Fault?s->Board.PollSource(s->Board.Context):-1;}
static int start(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized&&s->Detached&&!s->Fault?s->Board.StartHost(s->Board.Context):-1;}
static int stop(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized?s->Board.StopHost(s->Board.Context):-1;}
static int disable(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized?s->Board.DisableSource(s->Board.Context):-1;}
static int role(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized&&s->Detached?s->Board.RestoreDeviceRole(s->Board.Context):-1;}
static int safe(void *v){P13_WAIT_CDC_OWNER*s=v;return s&&s->Initialized&&!s->Fault&&s->Detached&&
 s->Board.HostStopped(s->Board.Context)==1&&s->Board.LocalSourceOff(s->Board.Context)==1&&s->Board.DeviceRoleSafe(s->Board.Context)==1;}
static int EFIAPI guard(VOID *v){return safe(v);}
static int restore(void *v){P13_WAIT_CDC_OWNER*s=v;
 if(!s||safe(s)!=1||EFI_ERROR(s->Handoff->Restore(guard,s))){if(s)s->Fault=TRUE;return -1;}
 s->Detached=FALSE;return 0;
}
static void emergency(void *v){P13_WAIT_CDC_OWNER*s=v;if(s&&s->Initialized)s->Board.EmergencyOff(s->Board.Context);}
EFI_STATUS P13WaitCdcOwnerInit(P13_WAIT_CDC_OWNER*s,P13001L_USB_HOST_HANDOFF*h,
                               CONST P13_WAIT_BOARD_IO*b,P13_HANDOFF_WAIT_IO*out){
 if(!s||!h||!b||!out||s->Initialized||s->Detached||s->Fault||h->Version!=1||h->Size<sizeof(*h)||
    !h->Acquire||!h->Restore||!b->CutoffReady||!b->LocalSourceOff||!b->PrepareWait||!b->PollSource||
    !b->StartHost||!b->StopHost||!b->HostStopped||!b->DisableSource||!b->RestoreDeviceRole||!b->DeviceRoleSafe||!b->EmergencyOff)return EFI_INVALID_PARAMETER;
 s->Handoff=h;s->Board=*b;s->Initialized=TRUE;
 out->ctx=s;out->cutoff_ready=cutoff;out->local_source_off=local;out->detach_cdc=detach;
 out->prepare_wait=prepare;out->poll_source=poll;out->start_host=start;out->stop_host=stop;
 out->disable_source=disable;out->restore_device_role=role;out->safe_to_restore_cdc=safe;
 out->restore_cdc=restore;out->emergency_off=emergency;return EFI_SUCCESS;
}
