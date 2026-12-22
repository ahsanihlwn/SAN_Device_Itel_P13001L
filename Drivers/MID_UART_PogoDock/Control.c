/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * ARM64 guest-only helper. No C runtime; never run/install this on the host PC.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <winsvc.h>
#include "Interface.h"

void *memset(void *Destination,int Value,size_t Count) {
  volatile BYTE *Cursor=(volatile BYTE *)Destination;
  while (Count--) *Cursor++=(BYTE)Value;
  return Destination;
}

static void Out(const char *Text) {
  DWORD Done;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),Text,(DWORD)lstrlenA(Text),&Done,NULL);
}
static void Hex(DWORD Value) {
  char B[11]="0x00000000";unsigned I;
  for (I=0;I<8;++I) B[9-I]="0123456789ABCDEF"[(Value>>(4*I))&15];
  Out(B);
}
static int Error(const char *Where) {
  DWORD Code=GetLastError();
  Out(Where);Out(" failed: ");Hex(Code);Out("\r\n");return 1;
}
static int Board(void) {
  BYTE Data[512],Sum=0;UINT N,I;
  N=GetSystemFirmwareTable(0x41435049,0x50434146,Data,sizeof(Data));
  if (N<36 || N>sizeof(Data)) return 1;
  if (Data[16]=='B' && Data[17]=='O' && Data[18]=='C' && Data[19]=='H' && Data[20]=='S') return 1;
  for (I=0;I<N;++I) Sum=(BYTE)(Sum+Data[I]);
  if (Sum) return 1;
  Out("MT6789 ACPI board identity matches.\r\n");return 0;
}
static int TrustCertificate(void) {
  WCHAR Path[MAX_PATH];DWORD N,Size,Read;HANDLE File;BYTE *Data;HCERTSTORE Store;
  const WCHAR *Stores[]={L"ROOT",L"TrustedPublisher"};unsigned I;BOOL Good=TRUE;
  N=GetModuleFileNameW(NULL,Path,MAX_PATH);
  if (!N || N>MAX_PATH-20) return Error("module path");
  while (N && Path[N-1]!=L'\\') --N;
  lstrcpyW(Path+N,L"MidUartTest.cer");
  File=CreateFileW(Path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
  if (File==INVALID_HANDLE_VALUE) return Error("test certificate open");
  Size=GetFileSize(File,NULL);
  if (!Size || Size>65536) {CloseHandle(File);return 1;}
  Data=HeapAlloc(GetProcessHeap(),0,Size);
  if (!Data) {CloseHandle(File);return 1;}
  if (!ReadFile(File,Data,Size,&Read,NULL) || Read!=Size) Good=FALSE;
  CloseHandle(File);
  for (I=0;Good && I<2;++I) {
    Store=CertOpenStore(CERT_STORE_PROV_SYSTEM_W,0,0,CERT_SYSTEM_STORE_LOCAL_MACHINE,Stores[I]);
    if (!Store) {Good=FALSE;break;}
    Good=CertAddEncodedCertificateToStore(Store,X509_ASN_ENCODING,Data,Size,
                                         CERT_STORE_ADD_REPLACE_EXISTING,NULL);
    CertCloseStore(Store,0);
  }
  HeapFree(GetProcessHeap(),0,Data);
  if (!Good) return Error("guest test certificate trust");
  Out("MT6789 test certificate trusted in this Windows guest.\r\n");return 0;
}
static int LoadProbes(WCHAR Drive) {
  WCHAR Tag[]=L"D:\\MIDVM.ID",Path[MAX_PATH],Registry[128];
  const WCHAR *Names[]={L"MidPogoWdm",L"MidPogoWdf"};
  const char *Labels[]={"WDM","KMDF"};
  const WCHAR *Values[]={L"ProbeEntered",L"ProbeResult"};
  SC_HANDLE Manager,Service;SERVICE_STATUS Status;DWORD N,ErrorCode,Value,Bytes;
  unsigned I,J;
  if (Drive<L'C' || Drive>L'Z' || Board()==0) return 1;
  Tag[0]=Drive;
  if (GetFileAttributesW(Tag)==INVALID_FILE_ATTRIBUTES) return Error("VM proof tag");
  N=GetModuleFileNameW(NULL,Path,MAX_PATH);
  if (!N || N>MAX_PATH-24) return Error("probe module path");
  while (N && Path[N-1]!=L'\\') --N;
  Manager=OpenSCManagerW(NULL,NULL,SC_MANAGER_CREATE_SERVICE);
  if (!Manager) return Error("guest service manager");
  for (I=0;I<2;++I) {
    lstrcpyW(Path+N,Names[I]);lstrcatW(Path,L".sys");
    Out(Labels[I]);Out(" create: ");
    Service=CreateServiceW(Manager,Names[I],Names[I],SERVICE_START|SERVICE_STOP|DELETE|SERVICE_QUERY_STATUS,
                           SERVICE_KERNEL_DRIVER,SERVICE_DEMAND_START,SERVICE_ERROR_NORMAL,
                           Path,NULL,NULL,NULL,NULL,NULL);
    if (!Service) {Error("CreateService");continue;}
    Out("success\r\n");
    if (!StartServiceW(Service,0,NULL)) Error("StartService");
    else Out("StartService success\r\n");
    if (QueryServiceStatus(Service,&Status)) {
      Out("state ");Hex(Status.dwCurrentState);Out(" exit ");Hex(Status.dwWin32ExitCode);
      Out(" specific ");Hex(Status.dwServiceSpecificExitCode);Out("\r\n");
    }
    lstrcpyW(Registry,L"SYSTEM\\CurrentControlSet\\Services\\");lstrcatW(Registry,Names[I]);
    for (J=0;J<2;++J) {
      Bytes=sizeof(Value);Value=0xffffffff;
      ErrorCode=RegGetValueW(HKEY_LOCAL_MACHINE,Registry,Values[J],RRF_RT_REG_DWORD,NULL,&Value,&Bytes);
      Out(J==0 ? "ProbeEntered query ":"ProbeResult query ");Hex(ErrorCode);
      Out(" value ");Hex(Value);Out("\r\n");
    }
    ControlService(Service,SERVICE_CONTROL_STOP,&Status);
    DeleteService(Service);CloseServiceHandle(Service);
  }
  CloseServiceHandle(Manager);return 0;
}
static HANDLE Open(void) {
  return CreateFileW(L"\\\\.\\MidUartPogo",GENERIC_READ|GENERIC_WRITE,
                    FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
}
static BOOL Status(HANDLE H,MID_POGO_STATUS *S) {
  DWORD N;return DeviceIoControl(H,MID_POGO_IOCTL_STATUS,NULL,0,S,sizeof(*S),&N,NULL)
                 && N==sizeof(*S) && S->Version==1 && S->Size==sizeof(*S);
}
static void Dec(DWORD Value) {
  char B[11];unsigned I=10;B[10]=0;
  do {B[--I]=(char)('0'+Value%10);Value/=10;} while (Value);
  Out(B+I);
}
static void Byte2(BYTE Value) {
  char B[3];B[0]="0123456789ABCDEF"[Value>>4];B[1]="0123456789ABCDEF"[Value&15];B[2]=0;Out(B);
}
/* Prints oldest-to-newest "delta_ms:byte"; a gap over 20 ms starts a new line. */
static int RawLog(void) {
  static MID_POGO_RAWLOG L;HANDLE H;DWORD N,I,Count,Start,Prev=0;
  H=Open();if (H==INVALID_HANDLE_VALUE) return Error("pogo device open");
  if (!DeviceIoControl(H,MID_POGO_IOCTL_RAWLOG,NULL,0,&L,sizeof(L),&N,NULL) || N!=sizeof(L) || L.Size!=sizeof(L)) {
    CloseHandle(H);return Error("pogo rawlog");
  }
  CloseHandle(H);
  Count=L.Total<MID_POGO_RAWLOG_ENTRIES ? L.Total:MID_POGO_RAWLOG_ENTRIES;
  Start=L.Total<MID_POGO_RAWLOG_ENTRIES ? 0:L.Head;
  Out("RAWLOG total ");Dec(L.Total);Out(" shown ");Dec(Count);
  Out(" wheelmult ");Dec(L.WheelMult);Out(" panmult ");Dec(L.PanMult);
  Out(" featureget ");Dec(L.FeatureGets);Out(" featureset ");Dec(L.FeatureSets);Out(" featurebad ");Dec(L.FeatureBad);Out(" badinfo ");Hex(L.BadInfo);Out("\r\n");
  Out("TOUCH touching ");Dec(L.Touching);Out(" mode ");Dec(L.Mode);Out(" held ");Dec(L.Held);
  Out(" touches ");Dec(L.Touches);Out(" lifts ");Dec(L.Lifts);Out(" flicks ");Dec(L.Flicks);Out(" holds ");Dec(L.Holds);
  Out(" x ");Hex((DWORD)L.VirtX);Out(" y ");Hex((DWORD)L.VirtY);Out(" vx ");Hex((DWORD)L.VelX);Out(" vy ");Hex((DWORD)L.VelY);Out("\r\n");
  for (I=0;I<Count;++I) {
    DWORD Index=(Start+I)%MID_POGO_RAWLOG_ENTRIES,Delta=I ? L.Time[Index]-Prev:0;
    if (I && Delta>20) Out("\r\n");
    Dec(Delta);Out(":");Byte2(L.Byte[Index]);Out(" ");
    Prev=L.Time[Index];
  }
  Out("\r\n");return 0;
}static BOOL SameFrame(const BYTE *A,const BYTE *B) {
  unsigned I;for (I=0;I<10;++I) if (A[I]!=B[I]) return FALSE;return TRUE;
}
/* Prints oldest-to-newest frames; identical consecutive frames collapse into xN with the span. */
static int Frames(void) {
  static MID_POGO_FRAMELOG L;HANDLE H;DWORD N,I,J,Count,Start,Run,First,Last,Prev=0;
  H=Open();if (H==INVALID_HANDLE_VALUE) return Error("pogo device open");
  if (!DeviceIoControl(H,MID_POGO_IOCTL_FRAMELOG,NULL,0,&L,sizeof(L),&N,NULL) || N!=sizeof(L) || L.Size!=sizeof(L)) {
    CloseHandle(H);return Error("pogo framelog");
  }
  CloseHandle(H);
  Count=L.Total<MID_POGO_FRAMELOG_ENTRIES ? L.Total:MID_POGO_FRAMELOG_ENTRIES;
  Start=L.Total<MID_POGO_FRAMELOG_ENTRIES ? 0:L.Head;
  Out("FRAMES total ");Dec(L.Total);Out(" shown ");Dec(Count);Out("\r\n");
  for (I=0;I<Count;I+=Run) {
    DWORD A=(Start+I)%MID_POGO_FRAMELOG_ENTRIES;
    Run=1;
    while (I+Run<Count && SameFrame(L.Data[A],L.Data[(Start+I+Run)%MID_POGO_FRAMELOG_ENTRIES])) ++Run;
    First=L.Time[A];Last=L.Time[(Start+I+Run-1)%MID_POGO_FRAMELOG_ENTRIES];
    Out("+");Dec(I ? First-Prev:0);Out("ms span ");Dec(Last-First);Out("ms ");
    for (J=0;J<=(DWORD)L.Data[A][0] && J<10;++J) {Byte2(L.Data[A][J]);Out(" ");}
    if (Run>1) {Out("x");Dec(Run);}
    Out("\r\n");Prev=Last;
  }
  return 0;
}
static void PrintStatus(const MID_POGO_STATUS *S) {
  Out("MIDPOGO V1 MODE ");Hex(S->HardwareMode);Out(" RX ");Hex(S->RxBytes);
  Out(" REPORTS ");Hex(S->Reports);Out(" ERR ");Hex(S->Errors);
  Out(" HID ");Hex(S->Submitted);Out(" LSR ");Hex(S->Lsr);
  Out(" FAULT ");Hex(S->Fault);Out("\r\n");
}
static BOOL Key(char C,BYTE *Usage,BYTE *Modifiers) {
  *Modifiers=0;
  if (C>='A' && C<='Z') {*Modifiers=2;C=(char)(C+32);}
  if (C>='a' && C<='z') {*Usage=(BYTE)(4+C-'a');return TRUE;}
  if (C>='1' && C<='9') {*Usage=(BYTE)(30+C-'1');return TRUE;}
  if (C=='0') {*Usage=39;return TRUE;}
  switch (C) {
  case ' ':*Usage=44;return TRUE;
  case '_':*Usage=45;*Modifiers=2;return TRUE;
  case '>':*Usage=55;*Modifiers=2;return TRUE;
  case ':':*Usage=51;*Modifiers=2;return TRUE;
  case '\\':*Usage=49;return TRUE;
  case '.':*Usage=55;return TRUE;
  case '\r':*Usage=40;return TRUE;
  default:return FALSE;
  }
}
static int VmType(WCHAR Drive) {
  char Text[]="echo MIDVHF_OK>D:\\MIDHID.OK\r";MID_POGO_STATUS S;HANDLE H;DWORD N;
  BYTE Report[8]={0},Empty[8]={0};unsigned I;
  if (Drive<L'C' || Drive>L'Z') return 1;
  /* Parent startnet returns to CMD before synthetic keys are submitted. */
  Sleep(5000);H=Open();
  if (H==INVALID_HANDLE_VALUE) return Error("VM HID open");
  if (!Status(H,&S) || S.HardwareMode!=0) {CloseHandle(H);return 1;}
  Text[15]=(char)Drive;
  for (I=0;Text[I];++I) {
    RtlZeroMemory(Report,sizeof(Report));
    if (!Key(Text[I],&Report[2],&Report[0])) {CloseHandle(H);return 1;}
    if (!DeviceIoControl(H,MID_POGO_IOCTL_VM_REPORT,Report,8,NULL,0,&N,NULL)) {
      CloseHandle(H);return Error("VM report submit");
    }
    Sleep(50);
    if (!DeviceIoControl(H,MID_POGO_IOCTL_VM_REPORT,Empty,8,NULL,0,&N,NULL)) {
      CloseHandle(H);return Error("VM key release");
    }
    Sleep(50);
  }
  CloseHandle(H);return 0;
}
static int VmPointer(WCHAR Drive) {
  WCHAR Tag[]=L"D:\\MIDVM.ID",Marker[]=L"D:\\MIDPTR.OK";
  HANDLE H,File;MID_POGO_STATUS S;POINT Before,After;DWORD N;unsigned I;
  BYTE Motion[]={5,2,0,40,20,0},Press[]={5,2,1,0,0,0},Release[]={5,2,0,0,0,0};
  const char Good[]="MID_POGO_POINTER_VHF_MOTION_AND_BUTTONS_OK\r\n";
  BOOL Passed=FALSE;
  if (Drive<L'C' || Drive>L'Z' || Board()==0) return 1;
  Tag[0]=Drive;Marker[0]=Drive;
  if (GetFileAttributesW(Tag)==INVALID_FILE_ATTRIBUTES) return Error("VM proof tag");
  H=Open();if (H==INVALID_HANDLE_VALUE) return Error("VM pointer open");
  if (!Status(H,&S) || S.HardwareMode!=0) {CloseHandle(H);return 1;}
  if (!SetCursorPos(200,200)) goto Done;
  Sleep(200);if (!GetCursorPos(&Before)) goto Done;
  if (!DeviceIoControl(H,MID_POGO_IOCTL_VM_WIRE,Motion,sizeof(Motion),NULL,0,&N,NULL)) goto Done;
  for (I=0;I<40;++I) {
    Sleep(50);if (!GetCursorPos(&After)) goto Done;
    if (After.x>Before.x && After.y>Before.y) break;
  }
  Out("POINTER before X ");Hex((DWORD)Before.x);Out(" Y ");Hex((DWORD)Before.y);
  Out(" after X ");Hex((DWORD)After.x);Out(" Y ");Hex((DWORD)After.y);Out("\r\n");
  if (I==40) goto Done;
  if (!DeviceIoControl(H,MID_POGO_IOCTL_VM_WIRE,Press,sizeof(Press),NULL,0,&N,NULL)) goto Done;
  Sleep(200);if (!(GetAsyncKeyState(VK_LBUTTON)&0x8000)) goto Done;
  if (!DeviceIoControl(H,MID_POGO_IOCTL_VM_WIRE,Release,sizeof(Release),NULL,0,&N,NULL)) goto Done;
  Sleep(200);if (GetAsyncKeyState(VK_LBUTTON)&0x8000) goto Done;
  File=CreateFileW(Marker,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
  if (File==INVALID_HANDLE_VALUE) goto Done;
  Passed=WriteFile(File,Good,sizeof(Good)-1,&N,NULL) && N==sizeof(Good)-1;
  if (!FlushFileBuffers(File)) Passed=FALSE;
  CloseHandle(File);
Done:
  DeviceIoControl(H,MID_POGO_IOCTL_VM_WIRE,Release,sizeof(Release),NULL,0,&N,NULL);
  CloseHandle(H);Out(Passed ? Good:"POINTER proof failed\r\n");return Passed ? 0:1;
}
void mainCRTStartup(void) {
  int Count,Code=1;LPWSTR *Args;HANDLE H;MID_POGO_STATUS S;unsigned I,Loops;
  Args=CommandLineToArgvW(GetCommandLineW(),&Count);
  if (!Args) ExitProcess(1);
  if (Count==2 && lstrcmpW(Args[1],L"--trust")==0) Code=TrustCertificate();
  else if (Count==2 && lstrcmpW(Args[1],L"--board")==0) Code=Board();
  else if (Count==2 && lstrcmpW(Args[1],L"--rawlog")==0) Code=RawLog();
  else if (Count==2 && lstrcmpW(Args[1],L"--frames")==0) Code=Frames();
  else if (Count==3 && lstrcmpW(Args[1],L"--load-probes")==0) Code=LoadProbes(Args[2][0]);
  else if (Count==3 && lstrcmpW(Args[1],L"--vm-type")==0) Code=VmType(Args[2][0]);
  else if (Count==3 && lstrcmpW(Args[1],L"--vm-pointer")==0) Code=VmPointer(Args[2][0]);
  else if (Count==2 && (lstrcmpW(Args[1],L"--status")==0 || lstrcmpW(Args[1],L"--watch")==0)) {
    Loops=lstrcmpW(Args[1],L"--watch")==0 ? 20:1;
    H=Open();
    if (H==INVALID_HANDLE_VALUE) Code=Error("pogo device open");
    else {
      Code=0;
      for (I=0;I<Loops;++I) {
        if (!Status(H,&S)) {Code=Error("pogo status");break;}
        PrintStatus(&S);if (Loops>1) Sleep(1000);
      }
      CloseHandle(H);
    }
  } else Out("midpogoctl --board | --trust | --status | --watch | --rawlog | --vm-type DRIVE | --load-probes DRIVE\r\n");
  LocalFree(Args);ExitProcess((UINT)Code);
}
