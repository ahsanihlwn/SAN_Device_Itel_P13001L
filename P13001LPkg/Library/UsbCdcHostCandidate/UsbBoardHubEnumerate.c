/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include "UsbBoardHubEnumerate.h"
static int reset(void*v,P13_ENUM_SPEED*speed){P13_BOARD_HUB_ENUM*s=v;P13_ENUM_SPEED actual;
 if(!s||!speed||s->Fault||!P13BoardEnumHealthy(&s->Root)||
    s->Root.ResetRoot(s->Root.Context,&actual)||actual<P13_ENUM_LOW||actual>P13_ENUM_HIGH||
    !P13BoardEnumHealthy(&s->Root)){if(s)s->Fault=TRUE;return -1;}
 s->Root.Speed=actual;*speed=actual;return 0;
}
static int target(void*v,P13_ENUM_SPEED root,P13_ENUM_SPEED device,uint8_t hub,uint8_t port,uint8_t addr,uint8_t packet){
 P13_BOARD_HUB_ENUM*s=v;P13_MUSB_EP0_TARGET p;uint8_t tt=0,ttport=0;
 if(!s||s->Fault||!P13BoardEnumHealthy(&s->Root)||root!=s->Root.Speed||
    device<P13_ENUM_LOW||device>P13_ENUM_HIGH||root<P13_ENUM_LOW||root>P13_ENUM_HIGH||
    (packet!=8&&packet!=16&&packet!=32&&packet!=64)||(!hub&&(port||device!=root))||
    (hub&&(!port||!s->HubConfigured||root==P13_ENUM_LOW))||
    (device==P13_ENUM_HIGH&&root!=P13_ENUM_HIGH)){if(s)s->Fault=TRUE;return -1;}
 if(hub&&root==P13_ENUM_HIGH&&device!=P13_ENUM_HIGH){
  if(!s->SingleTtVerified){s->Fault=TRUE;return -1;}tt=hub;ttport=port;
 }
 if(!P13MusbPlanTarget((P13_USB_SPEED)device,addr,root==P13_ENUM_HIGH,hub,tt,ttport,0,&p)||
    P13BoardHostPioTarget(s->Root.Host,&p,root==P13_ENUM_HIGH)!=P13_TARGET_APPLIED){s->Fault=TRUE;return -1;}
 s->Root.Packet=packet;return 0;
}
static int control(void*v,const uint8_t setup[8],uint8_t*data,uint16_t length,uint16_t*actual){
 P13_BOARD_HUB_ENUM*s=v;if(!s||s->Fault)return -1;
 if(P13BoardEnumControl(&s->Root,setup,data,length,actual)){s->Fault=TRUE;return -1;}return 0;
}
static void delay(void*v,uint32_t ms){P13_BOARD_HUB_ENUM*s=v;if(!s||s->Fault)return;P13BoardEnumDelay(&s->Root,ms);if(s->Root.Fault)s->Fault=TRUE;}
static int hub_configured(void*v,P13_ENUM_SPEED speed,const P13_USB_INTERFACE*hub){P13_BOARD_HUB_ENUM*s=v;
 if(!s||s->Fault||speed!=s->Root.Speed||!hub||hub->kind!=P13_USB_HUB||hub->alternate!=0||speed==P13_ENUM_LOW)return -1;
 if(speed==P13_ENUM_HIGH){if(hub->device_class!=9||hub->device_protocol!=1)return -1;s->SingleTtVerified=TRUE;}
 s->HubConfigured=TRUE;return 0;
}
P13_ROUTE_RESULT P13BoardEnumerateKeyboardViaHub(P13_BOARD_HUB_ENUM*s,int budget,UINT8 ports,P13_KEYBOARD_ROUTE*out){
 P13_ROUTE_IO io;P13_ROUTE_RESULT result;
 if(!s||!out||s->Fault||s->HubConfigured||s->HubRouteVerified||s->Root.Transfer.initialized||
    !s->Root.Host||!s->Root.NowMs||!s->Root.ServiceAndWait||!s->Root.ResetRoot||budget!=1||!ports||ports>126||
    !P13BoardEnumHealthy(&s->Root))return P13_ROUTE_INVALID;
 io.ctx=s;io.reset_root=reset;io.target=target;io.control=control;io.delay_ms=delay;io.hub_configured=hub_configured;
 result=P13KeyboardHubScan(&io,budget,ports,s->Root.Buffer,sizeof(s->Root.Buffer),out);
 if(result!=P13_ROUTE_OK||s->Fault||!P13BoardEnumHealthy(&s->Root)){
  s->Fault=TRUE;return result==P13_ROUTE_OK?P13_ROUTE_IO_ERROR:result;
 }
 if(out->hub){if(!s->HubConfigured||(out->root_speed==P13_ENUM_HIGH&&!s->SingleTtVerified)){s->Fault=TRUE;return P13_ROUTE_UNSUPPORTED;}s->HubRouteVerified=TRUE;}
 return P13_ROUTE_OK;
}
