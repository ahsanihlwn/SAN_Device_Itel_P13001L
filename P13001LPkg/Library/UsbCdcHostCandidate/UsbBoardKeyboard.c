/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
#include "UsbBoardKeyboard.h"
#include "../UsbDescriptorLib/UsbKeyboardInterval.h"
/* EDK II ConsoleInDevice marker (MdeModulePkg/Guid/ConsoleInDevice.h). */
STATIC EFI_GUID mConsoleInDevice={0xd3b36f2b,0xd551,0x11d4,{0x9a,0x46,0x00,0x90,0x27,0x3f,0xc1,0x4d}};

static EFI_STATUS StartRoute(P13_BOARD_KEYBOARD *s,P13_BOARD_HOST_PIO *host,
                             CONST P13_KEYBOARD_ROUTE *route,UINT8 ep,UINT64 now,int hub_verified){
 P13_MUSB_INTERRUPT_TARGET target;P13_MUSB_EP0_TARGET route_target;P13_USB_KEYBOARD_SESSION_IO io;
 UINT8 tt,ttport;
 EFI_STATUS status;UINT32 interval;
 if(!s||!host||!route||!ep||ep>15||s->Started||s->Fault)return EFI_INVALID_PARAMETER;
 /* Admission proves route shape only; hub descriptor, budget, TT and source
  * safety are external obligations and must be independently verified. */
 if((hub_verified!=0&&hub_verified!=1)||
    (!route->hub&&(route->port||route->root_speed!=route->device_speed))||
    (route->hub&&(!hub_verified||!route->port||route->hub>127||route->port>127||
                  route->hub==route->address||route->root_speed==P13_ENUM_LOW))||
    (route->device_speed==P13_ENUM_HIGH&&route->root_speed!=P13_ENUM_HIGH)||
    route->root_speed<P13_ENUM_LOW||route->root_speed>P13_ENUM_HIGH||
    route->device_speed<P13_ENUM_LOW||route->device_speed>P13_ENUM_HIGH||
    route->address==0||route->address>127||route->keyboard.kind!=P13_USB_HID_KEYBOARD||
    !route->keyboard.configuration||route->keyboard.alternate||
    (route->keyboard.endpoint&0xf0)!=0x80||!(route->keyboard.endpoint&0x0f)||
    (route->keyboard.ep0_packet!=8&&route->keyboard.ep0_packet!=16&&
     route->keyboard.ep0_packet!=32&&route->keyboard.ep0_packet!=64)||
    (route->device_speed==P13_ENUM_LOW&&route->keyboard.ep0_packet!=8)||
    (route->device_speed==P13_ENUM_HIGH&&route->keyboard.ep0_packet!=64)||
    route->keyboard.max_packet<8||
    !P13KeyboardIntervalMs(route->device_speed,route->keyboard.interval,&interval)||
    !P13MusbPlanInterruptIn((P13_USB_SPEED)route->device_speed,
      (UINT8)(route->keyboard.endpoint&0x0f),route->keyboard.interval,
      route->keyboard.max_packet,&target))return EFI_UNSUPPORTED;
 tt=(route->hub&&route->root_speed==P13_ENUM_HIGH&&route->device_speed!=P13_ENUM_HIGH)?route->hub:0;
 ttport=tt?route->port:0;
 if(!P13MusbPlanTarget((P13_USB_SPEED)route->device_speed,route->address,
      route->root_speed==P13_ENUM_HIGH,route->hub,tt,ttport,0,&route_target))return EFI_UNSUPPORTED;
 status=P13BoardHostRxOpen(&s->Rx,host,ep);
 if(EFI_ERROR(status)){if(s->Rx.Fault)s->Fault=TRUE;return status;}
 if(P13BoardHostRxTarget(&s->Rx,route->address,route_target.tx_hub_port,&target)!=P13_TARGET_APPLIED){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 io.Context=&s->Rx;io.Rx=s->Rx.Io;io.SourceOk=P13BoardHostRxHealthy;io.Abort=P13BoardHostRxAbort;
 status=P13UsbKeyboardSessionStartRoute(&s->Session,&io,route,now);
 if(EFI_ERROR(status)){s->Fault=TRUE;return status;}
 s->Started=TRUE;return EFI_SUCCESS;
}
EFI_STATUS P13BoardKeyboardStart(P13_BOARD_KEYBOARD *s,P13_BOARD_HOST_PIO *host,
                                 CONST P13_KEYBOARD_ROUTE *route,UINT8 ep,UINT64 now){
 return StartRoute(s,host,route,ep,now,0);
}
EFI_STATUS P13BoardKeyboardStartHub(P13_BOARD_KEYBOARD *s,P13_BOARD_HOST_PIO *host,
                                    CONST P13_KEYBOARD_ROUTE *route,UINT8 ep,UINT64 now,
                                    int hub_verified){
 if(!route||!route->hub||hub_verified!=1)return EFI_INVALID_PARAMETER;
 return StartRoute(s,host,route,ep,now,hub_verified);
}
EFI_STATUS P13BoardKeyboardTick(P13_BOARD_KEYBOARD *s,UINT64 now){EFI_STATUS status;
 if(!s||!s->Started||s->Fault)return EFI_NOT_READY;
 status=P13UsbKeyboardSessionTick(&s->Session,now);
 if(EFI_ERROR(status))s->Fault=TRUE;
 return status;
}
EFI_STATUS P13BoardKeyboardConnectConsole(P13_BOARD_KEYBOARD *s){EFI_STATUS status,cleanup;
 if(!s||!s->Started||s->Fault||s->ConsoleMarker)return EFI_NOT_READY;
 status=gBS->InstallProtocolInterface(&s->Session.Console.Handle,&mConsoleInDevice,EFI_NATIVE_INTERFACE,NULL);
 if(EFI_ERROR(status))return status;
 s->ConsoleMarker=TRUE;
 status=gBS->ConnectController(s->Session.Console.Handle,NULL,NULL,TRUE);
 if(EFI_ERROR(status)){
  cleanup=gBS->DisconnectController(s->Session.Console.Handle,NULL,NULL);
  if(EFI_ERROR(cleanup)&&cleanup!=EFI_NOT_FOUND){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
  cleanup=gBS->UninstallProtocolInterface(s->Session.Console.Handle,&mConsoleInDevice,NULL);
  if(EFI_ERROR(cleanup)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
  s->ConsoleMarker=FALSE;return status;
 }
 s->ConsoleConnected=TRUE;return EFI_SUCCESS;
}
EFI_STATUS P13BoardKeyboardDisconnectConsole(P13_BOARD_KEYBOARD *s){EFI_STATUS status;
 if(!s||!s->Started)return EFI_NOT_STARTED;
 if(!s->ConsoleMarker)return EFI_SUCCESS;
 status=gBS->DisconnectController(s->Session.Console.Handle,NULL,NULL);
 if(EFI_ERROR(status)&&status!=EFI_NOT_FOUND){s->Fault=TRUE;return status;}
 s->ConsoleConnected=FALSE;
 status=gBS->UninstallProtocolInterface(s->Session.Console.Handle,&mConsoleInDevice,NULL);
 if(EFI_ERROR(status)){s->Fault=TRUE;return status;}
 s->ConsoleMarker=FALSE;return EFI_SUCCESS;
}
EFI_STATUS P13BoardKeyboardStop(P13_BOARD_KEYBOARD *s){EFI_STATUS status;
 if(!s||!s->Started)return EFI_NOT_STARTED;
 status=P13BoardKeyboardDisconnectConsole(s);
 if(EFI_ERROR(status)){s->Fault=TRUE;return status;}
 status=P13UsbKeyboardSessionStop(&s->Session);
 if(EFI_ERROR(status)||P13BoardHostRxAbort(&s->Rx)){s->Fault=TRUE;return EFI_DEVICE_ERROR;}
 ZeroMem(&s->Rx,sizeof(s->Rx));s->Started=FALSE;return EFI_SUCCESS;
}
