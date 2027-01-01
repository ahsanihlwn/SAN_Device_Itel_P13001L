/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/UefiBootServicesTableLib.h>
#include "UsbKeyboardTimer.h"
/* A missed deadline is a fault, not permission to keep sourcing VBUS. The
 * independent cutoff remains necessary if the callback itself cannot run. */
STATIC VOID Trip(P13_KEYBOARD_TIMER *S){
 if(!S->Fault){S->Fault=TRUE;S->Running=FALSE;S->Io.EmergencyOff(S->Io.Context);}
}
STATIC VOID EFIAPI TimerCallback(EFI_EVENT Event,VOID *Context){
 P13_KEYBOARD_TIMER *S=Context;UINT64 Now;(VOID)Event;
 if(!S||!S->Running||S->Fault||S->Exited)return;
 Now=S->Io.NowMs(S->Io.Context);
 if(Now<S->LastMs||Now-S->LastMs>30||S->Io.GuardReady(S->Io.Context)!=1){Trip(S);return;}
 S->LastMs=Now;
 if(S->Exited||!S->Running)return;
 if(EFI_ERROR(S->Io.Tick(S->Io.Context,Now)))Trip(S);
}
STATIC VOID EFIAPI ExitCallback(EFI_EVENT Event,VOID *Context){
 P13_KEYBOARD_TIMER *S=Context;(VOID)Event;
 if(!S||S->Exited)return;
 S->Exited=TRUE;S->Running=FALSE;
 /* Must be nonblocking at TPL_NOTIFY; independent cutoff is still mandatory. */
 S->Io.EmergencyOff(S->Io.Context);
}
EFI_STATUS P13KeyboardTimerStart(P13_KEYBOARD_TIMER *S,CONST P13_KEYBOARD_TIMER_IO *Io){
 EFI_STATUS Status;
 if(!S||!Io||!Io->NowMs||!Io->GuardReady||!Io->SourceOff||!Io->Tick||!Io->EmergencyOff)return EFI_INVALID_PARAMETER;
 if(S->Started||S->Running||S->Fault||S->Exited||S->Periodic||S->ExitEvent)return EFI_ALREADY_STARTED;
 S->Io=*Io;
 if(Io->GuardReady(Io->Context)!=1){Trip(S);return EFI_NOT_READY;}
 S->LastMs=Io->NowMs(Io->Context);
 Status=gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,ExitCallback,S,&gEfiEventExitBootServicesGuid,&S->ExitEvent);
 if(EFI_ERROR(Status)){Trip(S);return Status;}
 Status=gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,TimerCallback,S,&S->Periodic);
 if(EFI_ERROR(Status)){Trip(S);if(!EFI_ERROR(gBS->CloseEvent(S->ExitEvent)))S->ExitEvent=NULL;return Status;}
 S->Started=TRUE;S->Running=TRUE;
 Status=gBS->SetTimer(S->Periodic,TimerPeriodic,100000); /* 10 ms */
 if(EFI_ERROR(Status)){
  Trip(S);S->Started=FALSE;
  if(!EFI_ERROR(gBS->CloseEvent(S->Periodic)))S->Periodic=NULL;
  if(!EFI_ERROR(gBS->CloseEvent(S->ExitEvent)))S->ExitEvent=NULL;
  return Status;
 }
 return EFI_SUCCESS;
}
EFI_STATUS P13KeyboardTimerQuiesce(P13_KEYBOARD_TIMER *S){
 EFI_STATUS Status;EFI_TPL Old;
 if(!S||!S->Started)return EFI_NOT_STARTED;
 if(S->Exited)return EFI_UNSUPPORTED;
 Old=gBS->RaiseTPL(TPL_NOTIFY);S->Running=FALSE;
 if(S->Io.GuardReady(S->Io.Context)!=1)Trip(S);
 gBS->RestoreTPL(Old);
 Status=gBS->SetTimer(S->Periodic,TimerCancel,0);
 if(EFI_ERROR(Status)){Trip(S);return EFI_DEVICE_ERROR;}
 return S->Fault?EFI_DEVICE_ERROR:EFI_SUCCESS;
}EFI_STATUS P13KeyboardTimerStop(P13_KEYBOARD_TIMER *S){
 EFI_STATUS Cancel,CloseTimer,CloseExit;EFI_TPL Old;
 if(!S||!S->Started)return EFI_NOT_STARTED;
 if(S->Exited)return EFI_UNSUPPORTED;
 Old=gBS->RaiseTPL(TPL_NOTIFY);S->Running=FALSE;
 if(S->Io.SourceOff(S->Io.Context)!=1)Trip(S);
 gBS->RestoreTPL(Old);
 Cancel=gBS->SetTimer(S->Periodic,TimerCancel,0);
 CloseTimer=gBS->CloseEvent(S->Periodic);CloseExit=gBS->CloseEvent(S->ExitEvent);
 if(EFI_ERROR(Cancel)||EFI_ERROR(CloseTimer)||EFI_ERROR(CloseExit)){Trip(S);return EFI_DEVICE_ERROR;}
 S->Periodic=NULL;S->ExitEvent=NULL;S->Started=FALSE;
 return S->Fault?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
