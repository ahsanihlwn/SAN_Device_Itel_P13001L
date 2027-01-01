/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * USB 2.0 / CDC ACM control requests, independent of controller MMIO.
 */
#include "CdcControl.h"
#include <Library/BaseMemoryLib.h>

STATIC UINT16 Le16(CONST UINT8 *P) { return P[0] | ((UINT16)P[1] << 8); }
STATIC CONST UINT8 mDevice[] = {
  18,1,0,2,2,2,0,64, CDC_VID&255,CDC_VID>>8,CDC_PID&255,CDC_PID>>8,
  0,1,1,2,3,1
};
STATIC CONST UINT8 mQualifier[] = {10,6,0,2,2,2,0,64,1,0};
STATIC CONST UINT8 mConfiguration[] = {
  9,2,67,0,2,1,0,0x80,50,
  9,4,0,0,1,2,2,1,0,
  5,0x24,0,0x10,1, 4,0x24,2,2, 5,0x24,6,0,1, 5,0x24,1,0,1,
  7,5,0x81,3,16,0,16,
  9,4,1,0,2,10,0,0,0,
  7,5,0x02,2,64,0,0, 7,5,0x82,2,64,0,0
};

VOID CdcReset(CDC_CONTROL *C, BOOLEAN HighSpeed) {
  ZeroMem(C,sizeof(*C));
  C->HighSpeed = HighSpeed;
  // 115200, 8N1. USB bulk speed is independent of this compatibility setting.
  C->Line[0]=0x00; C->Line[1]=0xc2; C->Line[2]=1; C->Line[6]=8;
}

STATIC BOOLEAN Descriptor(CDC_CONTROL *C, UINT8 Type, UINT8 Index, UINT16 Language) {
  CONST CHAR8 *Text;
  UINTN I, N;
  BOOLEAN HighSpeed = C->HighSpeed;
  if (Type==1 && Index==0 && Language==0) {
    CopyMem(C->Buffer,mDevice,sizeof(mDevice)); C->Length=sizeof(mDevice);
  } else if ((Type==2 || Type==7) && Index==0 && Language==0) {
    CopyMem(C->Buffer,mConfiguration,sizeof(mConfiguration));
    C->Length=sizeof(mConfiguration); C->Buffer[1]=Type;
    if (Type==7) HighSpeed=!HighSpeed;
    C->Buffer[43]=HighSpeed ? 9 : 16;
    C->Buffer[57]=C->Buffer[64]=HighSpeed ? 0 : 64;
    C->Buffer[58]=C->Buffer[65]=HighSpeed ? 2 : 0;
  } else if (Type==6 && Index==0 && Language==0) {
    CopyMem(C->Buffer,mQualifier,sizeof(mQualifier)); C->Length=sizeof(mQualifier);
  } else if (Type==3) {
    if (Index==0) {
      if (Language!=0) return FALSE;
      C->Buffer[0]=4; C->Buffer[1]=3; C->Buffer[2]=9; C->Buffer[3]=4; C->Length=4;
      return TRUE;
    }
    if (Language!=0x409) return FALSE;
    switch (Index) {
    case 1: Text="P13001L community"; break;
    case 2: Text="P13001L UEFI Console"; break;
    case 3: Text="P13001L-UEFI"; break;
    default: return FALSE;
    }
    for (N=0; Text[N]!=0; ++N) {}
    C->Length=(UINT16)(N*2+2); C->Buffer[0]=(UINT8)C->Length; C->Buffer[1]=3;
    for (I=0; I<N; ++I) { C->Buffer[2+I*2]=(UINT8)Text[I]; C->Buffer[3+I*2]=0; }
  } else return FALSE;
  return TRUE;
}

STATIC UINT8 Endpoint(UINT16 Index) {
  if (Index==0x81) return 1;
  if (Index==0x82) return 2;
  if (Index==0x02) return 4;
  return 0;
}

CDC_REPLY CdcSetup(CDC_CONTROL *C, CONST UINT8 S[8]) {
  UINT8 Type=S[0], Request=S[1], Ep;
  UINT16 Value=Le16(S+2), Index=Le16(S+4), Length=Le16(S+6);
  C->Length=0; C->Offset=0; C->Zlp=FALSE; C->Action=CdcNoAction; C->Value=Value;
  if (Type==0x80 && Request==6) {
    if (!Descriptor(C,(UINT8)(Value>>8),(UINT8)Value,Index)) return CdcStall;
  } else if (Type==0x80 && Request==8 && Value==0 && Index==0 && Length==1) {
    C->Buffer[0]=C->Configuration; C->Length=1;
  } else if ((Type==0x80 || Type==0x81 || Type==0x82) && Request==0 && Value==0 && Length==2) {
    if ((Type==0x80 && Index!=0) || (Type==0x81 && (Index>1 || !C->Configuration))) return CdcStall;
    Ep=Endpoint(Index);
    if (Type==0x82 && Index!=0 && Index!=0x80 && (!Ep || !C->Configuration)) return CdcStall;
    C->Buffer[0]=(Type==0x82 && (C->Halt&Ep)) ? 1 : 0;
    C->Buffer[1]=0; C->Length=2;
  } else if (Type==0 && Request==5 && Value<=127 && Index==0 && Length==0 && !C->Configuration) {
    C->Action=CdcAddress; return CdcStatus;
  } else if (Type==0 && Request==9 && Value<=1 && Index==0 && Length==0) {
    C->Action=CdcConfigure; return CdcStatus;
  } else if (Type==0x81 && Request==10 && Value==0 && Index<=1 && Length==1 && C->Configuration) {
    C->Buffer[0]=0; C->Length=1;
  } else if (Type==1 && Request==11 && Value==0 && Index<=1 && Length==0 && C->Configuration) {
    return CdcStatus;
  } else if (Type==2 && (Request==1 || Request==3) && Value==0 && Length==0 && C->Configuration && Endpoint(Index)) {
    C->Value=Endpoint(Index); C->Action=Request==1 ? CdcClearHalt : CdcSetHalt;
    return CdcStatus;
  } else if (Type==0xa1 && Request==0x21 && Value==0 && Index==0 && Length==7 && C->Configuration) {
    CopyMem(C->Buffer,C->Line,7); C->Length=7;
  } else if (Type==0x21 && Request==0x20 && Value==0 && Index==0 && Length==7 && C->Configuration) {
    return CdcDataOut;
  } else if (Type==0x21 && Request==0x22 && Value<=3 && Index==0 && Length==0 && C->Configuration) {
    C->Action=CdcControlLines; return CdcStatus;
  } else if (Type==0x21 && Request==0x23 && Index==0 && Length==0 && C->Configuration) {
    return CdcStatus; // SEND_BREAK: accepted, no electrical UART on this transport.
  } else return CdcStall;
  if (C->Length>Length) C->Length=Length;
  C->Zlp=(BOOLEAN)(C->Length<Length && (C->Length%64)==0);
  return CdcDataIn;
}

BOOLEAN CdcReceiveLine(CDC_CONTROL *C, CONST UINT8 *Data, UINTN Length) {
  if (Length!=7 || Data[4]>2 || Data[5]>4 || Data[6]<5 || Data[6]>8 ||
      (Data[0]|Data[1]|Data[2]|Data[3])==0) return FALSE;
  CopyMem(C->PendingLine,Data,7); C->Action=CdcLine;
  return TRUE;
}

UINTN CdcNextPacket(CDC_CONTROL *C, UINT8 Packet[64], BOOLEAN *Last) {
  UINTN Length=C->Length-C->Offset;
  if (Length>64) Length=64;
  CopyMem(Packet,C->Buffer+C->Offset,Length); C->Offset+=(UINT16)Length;
  *Last=(BOOLEAN)(C->Offset==C->Length && (!C->Zlp || Length==0));
  if (Length==0) C->Zlp=FALSE;
  return Length;
}

CDC_ACTION CdcComplete(CDC_CONTROL *C) {
  CDC_ACTION Action=C->Action;
  switch (Action) {
  case CdcAddress: C->Address=(UINT8)C->Value; break;
  case CdcConfigure: C->Configuration=(UINT8)C->Value; C->ControlLines=0; C->Halt=0; break;
  case CdcLine: CopyMem(C->Line,C->PendingLine,7); break;
  case CdcControlLines: C->ControlLines=(UINT8)C->Value; break;
  case CdcClearHalt: C->Halt&=(UINT8)~C->Value; break;
  case CdcSetHalt: C->Halt|=(UINT8)C->Value; break;
  default: break;
  }
  C->Action=CdcNoAction;
  return Action;
}
