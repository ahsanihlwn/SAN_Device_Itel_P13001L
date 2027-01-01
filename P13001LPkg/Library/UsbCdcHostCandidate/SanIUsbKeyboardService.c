/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/UefiBootServicesTableLib.h>
#include "SanIUsbKeyboardService.h"
STATIC EFI_GUID mServiceGuid=SAN_I_INPUT_SERVICE_GUID;
STATIC VOID EFIAPI ExitService(EFI_EVENT Event,VOID *Context){
 P13_SANI_USB_SERVICE *S=Context;(VOID)Event;
 if(!S||S->Exited)return;S->Exited=TRUE;
 /* Nonblocking only. The independent cutoff remains mandatory. */
 if(S->Owner)S->Owner->io.emergency_off(S->Owner->io.ctx);
}
STATIC EFI_STATUS EFIAPI Service(VOID *Context){
 P13_SANI_USB_SERVICE *S=Context;UINT64 Now;EFI_STATUS Status;
 if(!S||!S->Started||S->Fault||S->Exited||!S->Owner)return EFI_NOT_READY;
 Now=S->NowMs(S->ClockContext);
 if(!P13HandoffWaitPoll(S->Owner,Now)){
  if(S->Owner->state==P13_HW_CDC){S->Started=FALSE;return EFI_ABORTED;} /* clean timeout */
  if(S->Keyboard.Active)(VOID)P13BoardKeyboardOwnedStop(&S->Keyboard);
  S->Fault=TRUE;return EFI_DEVICE_ERROR;
 }
 if(S->Owner->state==P13_HW_ACTIVE&&!S->Keyboard.Active){
  Status=P13BoardKeyboardOwnedStart(&S->Keyboard,S->Owner,&S->KeyboardConfig);
  if(EFI_ERROR(Status)){P13HandoffWaitAbort(S->Owner);S->Fault=TRUE;return Status;}
 }
 if(S->Keyboard.Active){
  Status=P13BoardKeyboardOwnedTick(&S->Keyboard,S->NowMs(S->ClockContext));
  if(EFI_ERROR(Status)){
   /* Called at TPL_APPLICATION: perform the deferred quarantine teardown. */
   (VOID)P13BoardKeyboardOwnedStop(&S->Keyboard);S->Fault=TRUE;return Status;
  }
 }
 return EFI_SUCCESS;
}
EFI_STATUS P13SaniUsbServiceStart(P13_SANI_USB_SERVICE *S,P13_HANDOFF_WAIT *Owner,
 CONST P13_BOARD_KEYBOARD_OWNED_CONFIG *Config,UINT64 (*NowMs)(VOID *),VOID *ClockContext){
 EFI_STATUS Status;
 if(!S||!Owner||!Config||!NowMs||S->Installed||S->Started||S->Fault||S->Exited||S->Event||S->ExitEvent||Owner->state!=P13_HW_CDC)return EFI_INVALID_PARAMETER;
 S->Owner=Owner;S->KeyboardConfig=*Config;S->NowMs=NowMs;S->ClockContext=ClockContext;
 Status=gBS->CreateEvent(EVT_TIMER,TPL_APPLICATION,NULL,NULL,&S->Event);if(EFI_ERROR(Status))return Status;
 Status=gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,ExitService,S,&gEfiEventExitBootServicesGuid,&S->ExitEvent);
 if(EFI_ERROR(Status)){if(!EFI_ERROR(gBS->CloseEvent(S->Event)))S->Event=NULL;else S->Fault=TRUE;return Status;}
 S->Protocol.Version=1;S->Protocol.Size=sizeof(S->Protocol);S->Protocol.Event=S->Event;S->Protocol.Service=Service;S->Protocol.Context=S;
 Status=gBS->InstallProtocolInterface(&S->Handle,&mServiceGuid,EFI_NATIVE_INTERFACE,&S->Protocol);
 if(EFI_ERROR(Status)){
  if(!EFI_ERROR(gBS->CloseEvent(S->ExitEvent)))S->ExitEvent=NULL;else S->Fault=TRUE;
  if(!EFI_ERROR(gBS->CloseEvent(S->Event)))S->Event=NULL;else S->Fault=TRUE;return Status;
 }
 S->Installed=TRUE;
 Status=gBS->SetTimer(S->Event,TimerPeriodic,100000); /* 10 ms */
 if(EFI_ERROR(Status)){S->Fault=TRUE;goto fail;}
 if(!P13HandoffWaitBegin(Owner,NowMs(ClockContext))){S->Fault=TRUE;Status=EFI_DEVICE_ERROR;goto fail;}
 S->Started=TRUE;return EFI_SUCCESS;
fail:
 /* If a protocol cannot be uninstalled, keep its storage alive and failed. */
 gBS->SetTimer(S->Event,TimerCancel,0);
 if(!EFI_ERROR(gBS->UninstallProtocolInterface(S->Handle,&mServiceGuid,&S->Protocol))){
  S->Installed=FALSE;
  if(!EFI_ERROR(gBS->CloseEvent(S->ExitEvent)))S->ExitEvent=NULL;
  if(!EFI_ERROR(gBS->CloseEvent(S->Event)))S->Event=NULL;
 }
 return Status;
}
EFI_STATUS P13SaniUsbServiceStop(P13_SANI_USB_SERVICE *S){
 EFI_STATUS Status;BOOLEAN Failed=FALSE;
 if(!S||!S->Installed||S->Exited)return EFI_NOT_READY;
 if(EFI_ERROR(gBS->SetTimer(S->Event,TimerCancel,0)))Failed=TRUE;
 if(S->Keyboard.Active){if(EFI_ERROR(P13BoardKeyboardOwnedStop(&S->Keyboard)))Failed=TRUE;}
 else if(S->Owner&&(S->Owner->state==P13_HW_WAIT||S->Owner->state==P13_HW_ACTIVE)){
  if(!P13HandoffWaitStop(S->Owner))Failed=TRUE;
 }
 S->Started=FALSE;if(S->Owner&&S->Owner->state!=P13_HW_CDC)Failed=TRUE;
 Status=gBS->UninstallProtocolInterface(S->Handle,&mServiceGuid,&S->Protocol);
 if(EFI_ERROR(Status)){S->Fault=TRUE;return Status;}
 S->Installed=FALSE;
 if(EFI_ERROR(gBS->CloseEvent(S->ExitEvent)))Failed=TRUE;else S->ExitEvent=NULL;
 if(EFI_ERROR(gBS->CloseEvent(S->Event)))Failed=TRUE;else S->Event=NULL;
 if(Failed){S->Fault=TRUE;return EFI_DEVICE_ERROR;}return EFI_SUCCESS;
}
