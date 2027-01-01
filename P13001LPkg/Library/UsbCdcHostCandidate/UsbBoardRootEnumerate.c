/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include "UsbBoardRootEnumerate.h"

int P13BoardEnumHealthy(P13_BOARD_ROOT_ENUM *s){
 return s&&!s->Fault&&!s->Quarantined&&P13BoardHostPioHealthy(s->Host)==1;
}
static int target(void *v,uint8_t address,uint8_t packet){
 P13_BOARD_ROOT_ENUM *s=v;P13_MUSB_EP0_TARGET t;
 if(!P13BoardEnumHealthy(s)||(packet!=8&&packet!=16&&packet!=32&&packet!=64)||
    !P13MusbPlanTarget((P13_USB_SPEED)s->Speed,address,s->Speed==P13_ENUM_HIGH,0,0,0,0,&t)||
    P13BoardHostPioTarget(s->Host,&t,s->Speed==P13_ENUM_HIGH)!=P13_TARGET_APPLIED){s->Fault=TRUE;return -1;}
 s->Packet=packet;return 0;
}
static void cancel(P13_BOARD_ROOT_ENUM *s){
 if(s->Transfer.initialized&&s->Transfer.state==P13_CTL_PENDING)
  (void)P13AsyncControlCancel(&s->Transfer);
 if(s->Transfer.initialized&&s->Transfer.state==P13_CTL_QUARANTINED)s->Quarantined=TRUE;
 s->Fault=TRUE;
}
static int service(P13_BOARD_ROOT_ENUM *s){
 if(!P13BoardEnumHealthy(s)||s->ServiceAndWait(s->Context)!=0||!P13BoardEnumHealthy(s)){cancel(s);return -1;}
 return 0;
}
int P13BoardEnumControl(void *v,const uint8_t setup[8],uint8_t *data,uint16_t size,uint16_t *actual){
 P13_BOARD_ROOT_ENUM *s=v;P13_CTL_STATE state;UINT64 now;unsigned i;
 if(!actual||!setup||size>sizeof(s->Buffer)||(size&&!data)||!s->Packet||!P13BoardEnumHealthy(s))return -1;
 *actual=0;now=s->NowMs(s->Context);
 if(!P13AsyncControlBegin(&s->Transfer,&s->Host->Control,P13BoardHostPioHealthy,
                          P13BoardHostPioStopped,s->Host,setup,s->Packet,s->Buffer,size,now,250)){
  cancel(s);return -1;
 }
 /* A finite iteration cap also handles a broken or frozen monotonic clock. */
 for(i=0;i<512;i++){
  state=P13AsyncControlTick(&s->Transfer,s->NowMs(s->Context));
  if(state==P13_CTL_COMPLETE){
   if(s->Transfer.actual>size){cancel(s);return -1;}
   if(s->Transfer.actual)CopyMem(data,s->Buffer,s->Transfer.actual);
   *actual=s->Transfer.actual;return 0;
  }
  if(state!=P13_CTL_PENDING){cancel(s);return -1;}
  if(service(s))return -1;
 }
 cancel(s);return -1;
}
void P13BoardEnumDelay(void *v,uint32_t ms){P13_BOARD_ROOT_ENUM *s=v;UINT64 start,now,last;unsigned ticks=0;
 if(ms>1000){cancel(s);return;}start=last=s->NowMs(s->Context);
 if(start>UINT64_MAX-ms){cancel(s);return;}
 while(!s->Fault){
  now=s->NowMs(s->Context);
  if(now<last){cancel(s);return;}last=now;
  if(now-start>=ms)return;
  if(++ticks>4096||service(s)){cancel(s);return;}
 }
}
static int reset(void *v){P13_BOARD_ROOT_ENUM *s=v;P13_ENUM_SPEED speed;
 if(!P13BoardEnumHealthy(s)||s->ResetRoot(s->Context,&speed)||speed!=s->Speed||!P13BoardEnumHealthy(s)){cancel(s);return -1;}
 return 0;
}
P13_ENUM_RESULT P13BoardRootEnumerateKeyboard(P13_BOARD_ROOT_ENUM *s,P13_KEYBOARD_ROUTE *out){
 P13_ENUM_IO io;P13_USB_INTERFACE device;P13_ENUM_RESULT result;
 if(!s||!out||!s->Host||!s->NowMs||!s->ServiceAndWait||!s->ResetRoot||
    s->Fault||s->Quarantined||s->Transfer.initialized||!P13BoardEnumHealthy(s))return P13_ENUM_INVALID;
 if(s->ResetRoot(s->Context,&s->Speed)||s->Speed<P13_ENUM_LOW||s->Speed>P13_ENUM_HIGH||!P13BoardEnumHealthy(s)){
  cancel(s);return P13_ENUM_IO_ERROR;
 }
 io.context=s;io.control=P13BoardEnumControl;io.set_target=target;io.delay_ms=P13BoardEnumDelay;
 result=P13UsbBootEnumerateWithProbeReset(&io,s->Speed,1,s->Buffer,sizeof(s->Buffer),&device,reset,s);
 if(result!=P13_ENUM_OK||!P13BoardEnumHealthy(s)){s->Fault=TRUE;return result==P13_ENUM_OK?P13_ENUM_IO_ERROR:result;}
 if(device.kind!=P13_USB_HID_KEYBOARD){s->Fault=TRUE;return P13_ENUM_UNSUPPORTED;}
 out->keyboard=device;out->root_speed=s->Speed;out->device_speed=s->Speed;
 out->hub=0;out->port=0;out->address=1;return P13_ENUM_OK;
}
