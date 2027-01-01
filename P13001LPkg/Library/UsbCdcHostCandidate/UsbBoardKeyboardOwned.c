/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include "UsbBoardKeyboardOwned.h"
EFI_STATUS P13BoardKeyboardOwnedStart(P13_BOARD_KEYBOARD_OWNED*s,P13_HANDOFF_WAIT*owner,
                                     CONST P13_BOARD_KEYBOARD_OWNED_CONFIG*c){
 EFI_STATUS status;P13_BOARD_ROOT_ENUM *enumerator;
 if(!s||!owner||!c||s->Active||s->Fault||s->Owner||owner->state!=P13_HW_ACTIVE||
    !c->Fdt||!c->FdtSize||!c->OwnerAndPowerValid||!c->NowMs||!c->ServiceAndWait||
    !c->ResetRoot||!c->VerifyFifoReady||!c->RxEndpoint||c->RxEndpoint>15||
    c->HubMaxPorts>126||(c->HubMaxPorts&&!c->HubPowerBudgetVerified))return EFI_INVALID_PARAMETER;
 s->Owner=owner;
 if(c->OwnerAndPowerValid(c->Context)!=1){status=EFI_NOT_READY;goto fail;}
 status=P13BoardHostPioOpen(&s->Pio,c->Fdt,c->FdtSize,c->OwnerAndPowerValid,c->Context);
 if(EFI_ERROR(status))goto fail;
 if(c->VerifyFifoReady(c->Context)!=0||c->OwnerAndPowerValid(c->Context)!=1){status=EFI_DEVICE_ERROR;goto fail;}
 enumerator=c->HubMaxPorts?&s->HubEnumerator.Root:&s->Enumerator;
 enumerator->Host=&s->Pio;enumerator->Context=c->Context;enumerator->NowMs=c->NowMs;
 enumerator->ServiceAndWait=c->ServiceAndWait;enumerator->ResetRoot=c->ResetRoot;
 if(c->HubMaxPorts){
  if(P13BoardEnumerateKeyboardViaHub(&s->HubEnumerator,1,c->HubMaxPorts,&s->Route)!=P13_ROUTE_OK){status=EFI_DEVICE_ERROR;goto fail;}
 }else if(P13BoardRootEnumerateKeyboard(enumerator,&s->Route)!=P13_ENUM_OK){status=EFI_DEVICE_ERROR;goto fail;}
 if(s->Route.hub)status=P13BoardKeyboardStartHub(&s->Keyboard,&s->Pio,&s->Route,c->RxEndpoint,c->NowMs(c->Context),s->HubEnumerator.HubRouteVerified?1:0);
 else status=P13BoardKeyboardStart(&s->Keyboard,&s->Pio,&s->Route,c->RxEndpoint,c->NowMs(c->Context));
 if(EFI_ERROR(status))goto fail;
 status=P13BoardKeyboardConnectConsole(&s->Keyboard);if(EFI_ERROR(status))goto fail;
 s->Active=TRUE;return EFI_SUCCESS;
fail:
 if(s->Keyboard.Started)(void)P13BoardKeyboardStop(&s->Keyboard);
 P13HandoffWaitAbort(owner);s->Fault=TRUE;return status;
}
EFI_STATUS P13BoardKeyboardOwnedTick(P13_BOARD_KEYBOARD_OWNED*s,UINT64 now){
 EFI_STATUS status;
 if(!s||!s->Active||s->Fault||!s->Owner||s->Owner->state!=P13_HW_ACTIVE)return EFI_NOT_READY;
 status=P13BoardKeyboardTick(&s->Keyboard,now);
 if(EFI_ERROR(status)){
  s->Fault=TRUE;
  /* Nonblocking notification only. Full teardown is deferred to Stop. */
  s->Owner->io.emergency_off(s->Owner->io.ctx);
 }
 return status;
}
EFI_STATUS P13BoardKeyboardOwnedStop(P13_BOARD_KEYBOARD_OWNED*s){int failed;
 if(!s||!s->Owner||!s->Active)return EFI_NOT_STARTED;
 failed=s->Fault||s->Enumerator.Quarantined||s->HubEnumerator.Fault||
        s->HubEnumerator.Root.Quarantined||s->Keyboard.Fault||s->Pio.Fault;
 if(s->Keyboard.Started&&EFI_ERROR(P13BoardKeyboardStop(&s->Keyboard)))failed=1;
 s->Active=FALSE;
 if(failed){P13HandoffWaitAbort(s->Owner);s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 if(!P13HandoffWaitStop(s->Owner)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 return EFI_SUCCESS;
}
