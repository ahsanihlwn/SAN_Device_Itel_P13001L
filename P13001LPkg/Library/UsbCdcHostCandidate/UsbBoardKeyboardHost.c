/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include "UsbBoardKeyboardHost.h"

static int teardown(P13_BOARD_KEYBOARD_HOST *s){int failed=0;
 if(s->Keyboard.Started&&EFI_ERROR(P13BoardKeyboardStop(&s->Keyboard)))failed=1;
 if(s->Enumerator.Quarantined||s->Keyboard.Fault||s->Pio.Fault)failed=1;
 if(s->Lifecycle.state==P13_LIFE_ACTIVE){
  if(failed){
   /* An uncertain endpoint must never be returned to the CDC owner. */
   (void)s->Lifecycle.io.stop_host(s->Lifecycle.io.ctx);
   (void)s->Lifecycle.io.disable_source(s->Lifecycle.io.ctx);
   s->Lifecycle.state=P13_LIFE_QUARANTINED;
  }else if(!P13HostLifecycleStop(&s->Lifecycle))failed=1;
 }
 if(s->Lifecycle.state!=P13_LIFE_CDC)failed=1;
 s->Active=FALSE;if(failed)s->Fault=TRUE;return !failed;
}
EFI_STATUS P13BoardKeyboardHostStart(P13_BOARD_KEYBOARD_HOST *s,CONST P13_BOARD_KEYBOARD_HOST_CONFIG *c){
 EFI_STATUS status;
 if(!s||!c||s->Active||s->Fault||s->Lifecycle.initialized||!c->Fdt||!c->FdtSize||
    !c->OwnerAndPowerValid||!c->NowMs||!c->ServiceAndWait||!c->ResetRoot||
    !c->RxEndpoint||c->RxEndpoint>15)return EFI_INVALID_PARAMETER;
 if(!P13HostLifecycleInit(&s->Lifecycle,&c->Lifecycle)||!P13HostLifecycleStart(&s->Lifecycle)){
  s->Fault=TRUE;return EFI_DEVICE_ERROR;
 }
 status=P13BoardHostPioOpen(&s->Pio,c->Fdt,c->FdtSize,c->OwnerAndPowerValid,c->Context);
 if(EFI_ERROR(status))goto fail;
 s->Enumerator.Host=&s->Pio;s->Enumerator.Context=c->Context;s->Enumerator.NowMs=c->NowMs;
 s->Enumerator.ServiceAndWait=c->ServiceAndWait;s->Enumerator.ResetRoot=c->ResetRoot;
 if(P13BoardRootEnumerateKeyboard(&s->Enumerator,&s->Route)!=P13_ENUM_OK){status=EFI_DEVICE_ERROR;goto fail;}
 status=P13BoardKeyboardStart(&s->Keyboard,&s->Pio,&s->Route,c->RxEndpoint,c->NowMs(c->Context));
 if(EFI_ERROR(status))goto fail;
 status=P13BoardKeyboardConnectConsole(&s->Keyboard);if(EFI_ERROR(status))goto fail;
 s->Active=TRUE;return EFI_SUCCESS;
fail:
 (void)teardown(s);s->Fault=TRUE;return status;
}
EFI_STATUS P13BoardKeyboardHostTick(P13_BOARD_KEYBOARD_HOST *s,UINT64 now){EFI_STATUS status;
 if(!s||!s->Active||s->Fault)return EFI_NOT_READY;
 status=P13BoardKeyboardTick(&s->Keyboard,now);
 /* The owner must schedule Stop at TPL_APPLICATION immediately on failure;
  * it must independently remove source power even if the scheduler stalls. */
 if(EFI_ERROR(status))s->Fault=TRUE;
 return status;
}
EFI_STATUS P13BoardKeyboardHostStop(P13_BOARD_KEYBOARD_HOST *s){
 if(!s||!s->Active)return EFI_NOT_READY;
 return teardown(s)?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
