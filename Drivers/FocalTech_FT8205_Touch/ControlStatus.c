/* Read-only status client for the experimental touch source driver. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include "TouchStatus.h"
static void Out(const char *s){DWORD n;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,(DWORD)lstrlenA(s),&n,NULL);}
static void Number(uint32_t n){char s[11];unsigned i=10;s[i]=0;do{s[--i]=(char)('0'+n%10);n/=10;}while(n);Out(s+i);}
static void HexByte(uint8_t n){char s[3];s[0]="0123456789ABCDEF"[n>>4];s[1]="0123456789ABCDEF"[n&15];s[2]=0;Out(s);}
static void Field(const char *name,uint32_t value){Out(name);Out("=");Number(value);Out("\r\n");}
void mainCRTStartup(void){
 HANDLE h;FT8205_TOUCH_STATUS s;DWORD bytes=0;unsigned i;
 h=CreateFileW(L"\\\\.\\FocalTechFt8205",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
 if(h==INVALID_HANDLE_VALUE){Out("FT8205_TOUCH_STATUS_OPEN_FAILED\r\n");ExitProcess(1);}
 if(!DeviceIoControl(h,FT8205_TOUCH_IOCTL_STATUS,NULL,0,&s,sizeof(s),&bytes,NULL) || bytes!=sizeof(s) || s.Version!=4){
  CloseHandle(h);Out("FT8205_TOUCH_STATUS_QUERY_FAILED\r\n");ExitProcess(2);
 }
 CloseHandle(h);Field("Running",s.Running);Field("Transfers",s.Transfers);Field("Frames",s.Frames);
 Field("Idle",s.Idle);Field("Recovery",s.Recovery);Field("Invalid",s.Invalid);
 Field("Submits",s.Submits);Field("SubmitFailures",s.SubmitFailures);Field("LastParse",s.LastParse);
 Field("LastSpi",s.LastSpi);Field("LastActiveMask",s.LastActiveMask);Field("LastX",s.LastX);
 Field("LastY",s.LastY);Field("StopReason",s.StopReason);Field("PenFrames",s.PenFrames);
 Field("PenSubmits",s.PenSubmits);Field("PenSubmitFailures",s.PenSubmitFailures);Field("PenInvalid",s.PenInvalid);
 Out("LastPenPrefix=");for(i=0;i<sizeof(s.LastPenPrefix);i++)HexByte(s.LastPenPrefix[i]);Out("\r\n");
 Out("FT8205_TOUCH_STATUS_OK\r\n");ExitProcess(0);
}
