/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "UsbHostCdcOwner.h"
static int source_off(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 return s&&s->Initialized&&!s->Fault&&s->Board.SourceOff(s->Board.Context)==1;
}
static int pause_cdc(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 if(!s||!s->Initialized||s->Fault||s->Detached)return -1;
 if(EFI_ERROR(s->Handoff->Acquire())){s->Fault=TRUE;return -1;}
 s->Detached=TRUE;s->Restored=FALSE;return 0;
}
static int source_on(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 return s&&s->Initialized&&!s->Fault&&s->Detached?s->Board.EnableSource(s->Board.Context):-1;
}
static int init_host(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 return s&&s->Initialized&&!s->Fault&&s->Detached?s->Board.InitializeHost(s->Board.Context):-1;
}
static int stop_host(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 return s&&s->Initialized?s->Board.StopHost(s->Board.Context):-1;
}
static int disable_source(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 return s&&s->Initialized?s->Board.DisableSource(s->Board.Context):-1;
}
static int EFIAPI restore_guard(VOID*v){P13_USB_HOST_CDC_OWNER*s=v;
 if(!s||!s->Initialized||s->Fault||!s->Detached)return 0;
 return s->Board.HostStopped(s->Board.Context)==1&&s->Board.SourceOff(s->Board.Context)==1;
}
static int restore_cdc(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 if(!s||restore_guard(s)!=1||EFI_ERROR(s->Handoff->Restore(restore_guard,s))){if(s)s->Fault=TRUE;return -1;}
 s->Detached=FALSE;s->Restored=TRUE;return 0;
}
static int resume_cdc(void*v){P13_USB_HOST_CDC_OWNER*s=v;
 /* Restore already reinitializes and resumes CDC; do not resume twice. */
 return s&&s->Initialized&&!s->Fault&&s->Restored&&!s->Detached?0:-1;
}
EFI_STATUS P13UsbHostCdcOwnerInit(P13_USB_HOST_CDC_OWNER*s,P13001L_USB_HOST_HANDOFF*h,
                                 CONST P13_USB_HOST_BOARD_IO*b,P13_HOST_LIFECYCLE_IO*out){
 if(!s||!h||!b||!out||s->Initialized||s->Fault||h->Version!=1||h->Size<sizeof(*h)||
    !h->Acquire||!h->Restore||!b->SourceOff||!b->EnableSource||!b->InitializeHost||
    !b->StopHost||!b->DisableSource||!b->HostStopped)return EFI_INVALID_PARAMETER;
 s->Handoff=h;s->Board=*b;s->Initialized=TRUE;
 out->ctx=s;out->source_off=source_off;out->pause_cdc=pause_cdc;out->source_on=source_on;
 out->init_host=init_host;out->stop_host=stop_host;out->disable_source=disable_source;
 out->restore_cdc=restore_cdc;out->resume_cdc=resume_cdc;return EFI_SUCCESS;
}
