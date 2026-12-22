/* VM-only injector for a separately compiled root-enumerated driver. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <stdint.h>
#include "TouchStatus.h"
#define FT8205_VM_INJECT CTL_CODE(FILE_DEVICE_UNKNOWN,0x920,METHOD_BUFFERED,FILE_WRITE_DATA)
static void Out(const char *s){DWORD n;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,(DWORD)lstrlenA(s),&n,NULL);}
static void Packet(uint8_t *rx,const uint8_t *prefix){
 uint16_t crc=0xffff;unsigned i,b;for(i=0;i<93;i++)rx[i]=0;for(i=7;i<91;i++)rx[i]=0xff;
 for(i=0;i<15;i++)rx[7+i]=prefix[i];rx[3]=1;
 for(i=7;i<91;i++){crc^=rx[i];for(b=0;b<8;b++)crc=(uint16_t)((crc>>1)^((crc&1)?0x8408:0));}
 rx[91]=(uint8_t)crc;rx[92]=(uint8_t)(crc>>8);
}
void mainCRTStartup(void){
 const uint8_t samples[5][15]={{0,1,0x82,0x15,4,0x3d,0x19,0xb0,0xff,0xff,0xff,0xff,0xff,0xff,0xff},
  {0,0xb0,3,2,0x34,0x56,0x78,0x90,0x80,0,0,0,0,0,0},
  {0,1,0x82,0x15,4,0x3d,0x19,0xb0,0xff,0xff,0xff,0xff,0xff,0xff,0xff},
  {0,1,0x82,0x5e,4,0x32,0x17,0xa0,0xff,0xff,0xff,0xff,0xff,0xff,0xff},
  {0,0,0x41,0xd2,4,0x4c,0,0,0xff,0xff,0xff,0xff,0xff,0xff,0xff}};
 uint8_t rx[93];DWORD bytes;unsigned i;UINT32 count=0;HANDLE h;POINTER_DEVICE_INFO *devices;BOOL found=FALSE,foundPen=FALSE;
 FT8205_TOUCH_STATUS status;
 h=CreateFileW(L"\\\\.\\FocalTechFt8205Vm",GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
 if(h==INVALID_HANDLE_VALUE){Out("open error\r\n");ExitProcess(1);}
 for(i=0;i<5;i++){
  Packet(rx,samples[i]);
  if(!DeviceIoControl(h,FT8205_VM_INJECT,rx,sizeof(rx),NULL,0,&bytes,NULL)){
   Out("inject error\r\n");CloseHandle(h);ExitProcess(2);
  }
  Sleep(30);
 }
 if(!DeviceIoControl(h,FT8205_TOUCH_IOCTL_STATUS,NULL,0,&status,sizeof(status),&bytes,NULL) ||
    bytes!=sizeof(status) || status.Version!=4 || !status.Running || status.Frames<4 || status.Submits<7 ||
    status.PenFrames!=1 || status.PenSubmits<2 || status.PenSubmitFailures || status.PenInvalid ||
    status.LastPenPrefix[1]!=0xb0 || status.LastActiveMask!=0 || status.StopReason!=0){Out("status query failed\r\n");CloseHandle(h);ExitProcess(6);}
 CloseHandle(h);Out("FT8205_TOUCH_VM_STATUS_OK\r\n");
 Out("FT8205_TOUCH_VM_INJECT_OK\r\n");
 if(!GetPointerDevices(&count,NULL) || !count || count>128){Out("pointer query unavailable\r\n");ExitProcess(3);}
 devices=HeapAlloc(GetProcessHeap(),0,count*sizeof(*devices));
 if(!devices || !GetPointerDevices(&count,devices)){Out("pointer enumeration failed\r\n");ExitProcess(4);}
 for(i=0;i<count;i++){
  if(devices[i].pointerDeviceType==POINTER_DEVICE_TYPE_TOUCH)found=TRUE;
  if(devices[i].pointerDeviceType==POINTER_DEVICE_TYPE_INTEGRATED_PEN || devices[i].pointerDeviceType==POINTER_DEVICE_TYPE_EXTERNAL_PEN)foundPen=TRUE;
 }
 HeapFree(GetProcessHeap(),0,devices);
 if(!found){Out("Windows touch pointer not enumerated\r\n");ExitProcess(5);}
 if(!foundPen){Out("Windows pen pointer not enumerated\r\n");ExitProcess(7);}
 Out("FT8205_TOUCH_VM_POINTER_ENUMERATED\r\nFT8205_PEN_VM_POINTER_ENUMERATED\r\n");ExitProcess(0);
}
