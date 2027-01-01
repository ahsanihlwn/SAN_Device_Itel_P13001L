/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Experimental guarded volatile FocalTech recovery. No physical storage writes.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <libfdt.h>
#include <Library/DxeServicesLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include "../../Applications/UfsAudit/Sha256.h"
#include "BootInfo.h"
#include "RecoveryGuard.h"
#include "../../Applications/Fastboot/BootloaderConfig.h"
extern EFI_GUID gP13001LBootInfoHobGuid;
extern int TouchRecoverRun(const unsigned char *,unsigned int,
 int (*)(void *,unsigned int,unsigned int *),int (*)(void *,unsigned int,unsigned int),
 void (*)(void *,unsigned int),int (*)(void *),unsigned int *,unsigned int *);
STATIC MTK_GUARD_STATE mGuard;
int TouchFrameProgress(void *Context);
STATIC MTK_U32 GuardRead(MTK_U64 A, VOID *C) {(VOID)C; return MmioRead32((UINTN)A);}
STATIC VOID GuardWrite(MTK_U64 A, MTK_U32 V, VOID *C) {
  (VOID)C; MmioWrite32((UINTN)A,V); __asm__ volatile("dsb sy" ::: "memory");
}
int TouchFrameProgress(void *Context) { (void)Context; MtkGuardPet(&mGuard,GuardWrite,NULL); return 1; }
STATIC BOOLEAN Reg(CONST VOID *F, INT32 Node, UINT32 Base) {
  INT32 Len; CONST fdt32_t *P = fdt_getprop(F, Node, "reg", &Len);
  return P && Len >= 16 && !fdt32_to_cpu(P[0]) && fdt32_to_cpu(P[1]) == Base &&
         !fdt32_to_cpu(P[2]) && fdt32_to_cpu(P[3]) >= 0x1000;
}
STATIC BOOLEAN Enabled(CONST VOID *F, INT32 Node) {
  INT32 Len; CONST CHAR8 *P=fdt_getprop(F,Node,"status",&Len);
  return !P || fdt_stringlist_contains(P,Len,"okay") || fdt_stringlist_contains(P,Len,"ok");
}
STATIC EFI_STATUS BoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info; CONST VOID *F; CONST fdt32_t *P;
  P13001L_BOOTLOADER_CONFIG Config; INT32 Spi, Touch, Infra, Top, Pll, Gpio, Len;
  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  F = (CONST VOID *)(UINTN)Info->FdtAddress;
  if (EFI_ERROR(ReadBootloaderConfig(F, Info->FdtSize, &Config)) ||
      fdt_node_check_compatible(F, 0, "mediatek,MT6789")) return EFI_UNSUPPORTED;
  Spi = fdt_path_offset(F, "/soc/spi0@1100a000");
  if (Spi < 0 || fdt_node_check_compatible(F,Spi,"mediatek,mt6789-spi") || !Enabled(F,Spi)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Spi,"reg",&Len);
  if (!P || Len != 16 || fdt32_to_cpu(P[0]) != 0 || fdt32_to_cpu(P[1]) != 0x1100a000U ||
      fdt32_to_cpu(P[2]) != 0 || fdt32_to_cpu(P[3]) < 0x100U) return EFI_UNSUPPORTED;
  Touch = fdt_subnode_offset(F,Spi,"focaltech@0");
  if (Touch < 0 || fdt_node_check_compatible(F,Touch,"focaltech,fts") || !Enabled(F,Touch)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Touch,"reg",&Len);
  if (!P || Len!=4 || fdt32_to_cpu(P[0])!=0) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Touch,"spi-max-frequency",&Len);
  if (!P || Len!=4 || fdt32_to_cpu(P[0])!=6000000U) return EFI_UNSUPPORTED;
  if (fdt_stringlist_search(F,Spi,"clock-names","parent-clk") != 0 ||
      fdt_stringlist_search(F,Spi,"clock-names","sel-clk") != 1 ||
      fdt_stringlist_search(F,Spi,"clock-names","spi-clk") != 2) return EFI_UNSUPPORTED;
  P = fdt_getprop(F,Spi,"clocks",&Len);
  if (!P || Len != 24 || fdt32_to_cpu(P[1]) != 127 || fdt32_to_cpu(P[3]) != 18 ||
      fdt32_to_cpu(P[5]) != 19 || fdt32_to_cpu(P[0]) != fdt32_to_cpu(P[2])) return EFI_UNSUPPORTED;
  Top = fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[0]));
  Infra = fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[4]));
  if (Infra < 0 || Top < 0 || fdt_node_check_compatible(F,Infra,"mediatek,mt6789-infracfg_ao") ||
      fdt_node_check_compatible(F,Top,"mediatek,mt6789-topckgen") ||
      !Reg(F,Infra,0x10001000U) || !Reg(F,Top,0x10000000U)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Top,"#clock-cells",&Len);
  if (!P || Len != 4 || fdt32_to_cpu(P[0]) != 1) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Infra,"#clock-cells",&Len);
  if (!P || Len != 4 || fdt32_to_cpu(P[0]) != 1) return EFI_UNSUPPORTED;
  Pll=fdt_path_offset(F,"/syscon@1000C000");
  if (Pll < 0 || fdt_node_check_compatible(F,Pll,"mediatek,mt6789-apmixedsys") ||
      !Reg(F,Pll,0x1000c000U)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Touch,"focaltech,reset-gpio",&Len);
  if (!P || Len!=12 || fdt32_to_cpu(P[1])!=152 || fdt32_to_cpu(P[2])!=0) return EFI_UNSUPPORTED;
  Gpio=fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[0]));
  if (Gpio<0 || fdt_node_check_compatible(F,Gpio,"mediatek,mt6789-pinctrl") ||
      !Reg(F,Gpio,0x10005000U) || !fdt_getprop(F,Gpio,"gpio-controller",NULL)) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}
STATIC int ProbeRead(void *Context,unsigned int Offset,unsigned int *Value) {
  (VOID)Context;
  if (!Value || (Offset!=0 && Offset!=4 && Offset!=0x14 && Offset!=0x18 &&
                 Offset!=0x1c && Offset!=0x20 && Offset!=0x24 && Offset!=0x28)) return 0;
  *Value=MmioRead32(0x1100a000U+Offset);return 1;
}
STATIC int ProbeWrite(void *Context,unsigned int Offset,unsigned int Value) {
  (VOID)Context;
  if (Offset!=0 && Offset!=4 && Offset!=0x10 && Offset!=0x18 && Offset!=0x24 && Offset!=0x28) return 0;
  MmioWrite32(0x1100a000U+Offset,Value);return 1;
}
STATIC void ProbeStall(void *Context,unsigned int Microseconds) {(VOID)Context;gBS->Stall(Microseconds);}

/* A private FV RAW payload; only its exact validated stock hash is accepted. */
STATIC EFI_GUID mTouchPayloadGuid={0xbdc5af80,0x86a6,0x4a48,{0xb4,0x0e,0xf7,0x13,0xb1,0x30,0x1a,0x01}};
STATIC EFI_STATUS LoadFirmware(UINT8 **Out) {
  STATIC CONST UINT8 Expected[32]={0x61,0xe5,0x5b,0x66,0x50,0xd8,0xc7,0x4b,0x33,0xbd,0xd7,0x07,0x81,0x02,0xf1,0x5a,0x36,0x11,0xe4,0x7a,0x00,0x2b,0x9c,0x9a,0xb7,0x8c,0xdb,0xbc,0x5f,0x3a,0xcd,0xc4};
  VOID *Data=NULL; UINTN Size=0,I; UINT8 Digest[32]; P13_SHA256 Hash; EFI_STATUS S;
  S=GetSectionFromAnyFv(&mTouchPayloadGuid,EFI_SECTION_RAW,0,&Data,&Size);
  if(EFI_ERROR(S))return S;
  if(Size!=124764){gBS->FreePool(Data);return EFI_BAD_BUFFER_SIZE;}
  P13Sha256Init(&Hash);P13Sha256Update(&Hash,Data,(MTK_U32)Size);P13Sha256Final(&Hash,Digest);
  for(I=0;I<32;I++)if(Digest[I]!=Expected[I]){gBS->FreePool(Data);return EFI_SECURITY_VIOLATION;}
  *Out=Data;return EFI_SUCCESS;
}
extern int TouchBootReadIdentity(int (*)(void *,unsigned int,unsigned int *),
 int (*)(void *,unsigned int,unsigned int),void (*)(void *,unsigned int),
 int (*)(void *),unsigned char *,unsigned char *);
extern int TouchBootReadFrame(int (*)(void *,unsigned int,unsigned int *),
 int (*)(void *,unsigned int,unsigned int),void (*)(void *,unsigned int),
 unsigned char *,unsigned short *,unsigned short *);

STATIC BOOLEAN TouchSpiPrereqsReady(VOID) {
 UINT32 Gate=MmioRead32(0x10001094U),Mux=MmioRead32(0x10000070U);
 UINT32 Con0=MmioRead32(0x1000c350U),Con1=MmioRead32(0x1000c354U),Con3=MmioRead32(0x1000c35cU);
 UINT32 ResetMode=MmioRead32(0x10005430U),ResetDir=MmioRead32(0x10005040U);
 UINT32 ResetOut=MmioRead32(0x10005140U),ResetIn=MmioRead32(0x10005240U);
 UINT32 ModesA=MmioRead32(0x10005330U),ModesB=MmioRead32(0x10005340U);
 return !((Gate&2U)||(Mux&(1U<<23))||((Mux>>16)&7U)!=4U||!(Con0&1U)||Con1!=0x031d89d8U||
    !(Con3&1U)||(Con3&2U)||(ResetMode&15U)||((ModesA>>24)&0xffU)!=0x11U||
    (ModesB&0xffU)!=0x11U||!(ResetDir&(1U<<24))||!(ResetOut&(1U<<24))||!(ResetIn&(1U<<24)));
}

/* ---- Standard UEFI EFI_ABSOLUTE_POINTER_PROTOCOL for BIOS Touch UI ---- */
STATIC BOOLEAN mTouchPtrInstalled = FALSE;
STATIC BOOLEAN mTouchExited = FALSE;
STATIC BOOLEAN mTouchActive = FALSE;
STATIC BOOLEAN mTouchPending = FALSE;
STATIC UINT16  mTouchX = 0;
STATIC UINT16  mTouchY = 0;
STATIC UINT64  mLastPollNs = 0;
STATIC EFI_EVENT mTouchExitEvent = NULL;
STATIC EFI_ABSOLUTE_POINTER_MODE mTouchMode = { 0, 0, 0, 1200, 1920, 0, 0 };
STATIC EFI_ABSOLUTE_POINTER_PROTOCOL mTouchPtr;
STATIC struct {
 VENDOR_DEVICE_PATH Vendor;
 EFI_DEVICE_PATH_PROTOCOL End;
} mTouchPath = {
 {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, {sizeof(VENDOR_DEVICE_PATH), 0}},
  {0xbdc5af80,0x86a6,0x4a48,{0xb4,0x0e,0xf7,0x13,0xb1,0x30,0x1a,0x03}}},
 {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {sizeof(EFI_DEVICE_PATH_PROTOCOL), 0}}
};

STATIC VOID TouchPollHardware(VOID) {
 UINT64 NowNs;
 unsigned char active = 0;
 unsigned short x = mTouchX, y = mTouchY;
 if (mTouchExited || !mTouchPtrInstalled) return;
 NowNs = GetTimeInNanoSecond(GetPerformanceCounter());
 if (mLastPollNs != 0 && NowNs >= mLastPollNs && (NowNs - mLastPollNs) < 10000000ULL) {
  return;
 }
 mLastPollNs = NowNs;
 if (!TouchSpiPrereqsReady()) return;
 if (!TouchBootReadFrame(ProbeRead, ProbeWrite, ProbeStall, &active, &x, &y)) return;
 if (active) {
  if (x >= 1200u) x = 1199u;
  if (y >= 1920u) y = 1919u;
  if (!mTouchActive || x != mTouchX || y != mTouchY) {
   mTouchActive = TRUE;
   mTouchX = x;
   mTouchY = y;
   mTouchPending = TRUE;
  }
 } else {
  if (mTouchActive) {
   mTouchActive = FALSE;
   mTouchPending = TRUE;
  }
 }
}

STATIC EFI_STATUS EFIAPI TouchAbsReset(
 IN EFI_ABSOLUTE_POINTER_PROTOCOL *This,
 IN BOOLEAN ExtendedVerification
) {
 (VOID)This; (VOID)ExtendedVerification;
 mTouchActive = FALSE;
 mTouchPending = FALSE;
 mLastPollNs = 0;
 return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI TouchAbsGetState(
 IN EFI_ABSOLUTE_POINTER_PROTOCOL *This,
 OUT EFI_ABSOLUTE_POINTER_STATE *State
) {
 (VOID)This;
 if (State == NULL) return EFI_INVALID_PARAMETER;
 if (mTouchExited || !mTouchPtrInstalled) return EFI_NOT_READY;
 TouchPollHardware();
 if (!mTouchPending) return EFI_NOT_READY;
 mTouchPending = FALSE;
 State->CurrentX = mTouchX;
 State->CurrentY = mTouchY;
 State->CurrentZ = 0;
 State->ActiveButtons = mTouchActive ? EFI_ABSP_TouchActive : 0u;
 return EFI_SUCCESS;
}

STATIC VOID EFIAPI TouchAbsWait(IN EFI_EVENT Event, IN VOID *Context) {
 (VOID)Context;
 TouchPollHardware();
 if (mTouchPending) gBS->SignalEvent(Event);
}

STATIC VOID EFIAPI TouchOnExitBoot(IN EFI_EVENT Event, IN VOID *Context) {
 (VOID)Event; (VOID)Context;
 mTouchExited = TRUE;
 mTouchPending = FALSE;
}

EFI_STATUS TouchInstallAbsolutePointer(VOID) {
 EFI_STATUS Status;
 EFI_HANDLE Handle = NULL;
 if (mTouchPtrInstalled) return EFI_SUCCESS;
 mTouchPtr.Reset = TouchAbsReset;
 mTouchPtr.GetState = TouchAbsGetState;
 mTouchPtr.Mode = &mTouchMode;
 Status = gBS->CreateEvent(EVT_NOTIFY_WAIT, TPL_NOTIFY, TouchAbsWait, NULL, &mTouchPtr.WaitForInput);
 if (EFI_ERROR(Status)) return Status;
 Status = gBS->CreateEventEx(EVT_NOTIFY_SIGNAL, TPL_NOTIFY, TouchOnExitBoot, NULL,
                             &gEfiEventExitBootServicesGuid, &mTouchExitEvent);
 if (EFI_ERROR(Status)) {
  gBS->CloseEvent(mTouchPtr.WaitForInput);
  return Status;
 }
 Status = gBS->InstallMultipleProtocolInterfaces(&Handle,
                                                 &gEfiDevicePathProtocolGuid, &mTouchPath,
                                                 &gEfiAbsolutePointerProtocolGuid, &mTouchPtr,
                                                 NULL);
 if (EFI_ERROR(Status)) {
  gBS->CloseEvent(mTouchExitEvent);
  gBS->CloseEvent(mTouchPtr.WaitForInput);
  return Status;
 }
 mTouchPtrInstalled = TRUE;
 DEBUG((DEBUG_INFO, "P13001L FT8205: EFI_ABSOLUTE_POINTER_PROTOCOL installed (1200x1920)\n"));
 return EFI_SUCCESS;
}

EFI_STATUS TouchInitialize(VOID) {
 EFI_STATUS Status; UINT8 *Firmware=NULL; int Result; UINT32 Last=0,Completed=0;
 unsigned char Id=0,Version=0;
 Status=BoardCheck();if(EFI_ERROR(Status)){DEBUG((DEBUG_INFO,"Touch SPI clock board check: %r\n",Status));return Status;}
 Status=LoadFirmware(&Firmware);if(EFI_ERROR(Status))return Status;
 if(!MtkGuardArm(&mGuard,5,GuardRead,GuardWrite,NULL)){gBS->FreePool(Firmware);return EFI_DEVICE_ERROR;}
 if(!TouchSpiPrereqsReady()){
  Status=MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL)?EFI_NOT_READY:EFI_DEVICE_ERROR;
  gBS->FreePool(Firmware);
  return Status;
 }
 if(TouchBootReadIdentity(ProbeRead,ProbeWrite,ProbeStall,TouchFrameProgress,&Id,&Version) && Id==0x82 && Version==0x8e){
  Status=MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL)?EFI_SUCCESS:EFI_DEVICE_ERROR;
  gBS->FreePool(Firmware);return Status;
 }
 DEBUG((DEBUG_INFO,"Beginning guarded one-shot volatile touch firmware recovery.\n"));
 Result=TouchRecoverRun(Firmware,124764,ProbeRead,ProbeWrite,ProbeStall,TouchFrameProgress,&Last,&Completed);
 if(Result==0 && (!TouchBootReadIdentity(ProbeRead,ProbeWrite,ProbeStall,TouchFrameProgress,&Id,&Version) || Id!=0x82 || Version!=0x8e)) Result=-1;
 Status=MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL)?EFI_SUCCESS:EFI_DEVICE_ERROR;
 gBS->FreePool(Firmware);DEBUG((DEBUG_INFO,"Recovery sequence result: %d; guard: %r; last command %02x; completed %u.\n",Result,Status,Last,Completed));
 if(EFI_ERROR(Status))return Status;
 return Result==0?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
