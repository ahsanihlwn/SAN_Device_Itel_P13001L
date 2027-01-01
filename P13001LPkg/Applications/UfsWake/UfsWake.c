/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Manual UFS reset/link probe. No SCSI, query, DMA or media commands.
 * Reset tuple/timing matches the device's compiled ufs-mediatek-mod.ko:
 * SMC C2000276, x1=2, x2=0; >=10us; x2=1; >=10ms.
 */
#include <PiDxe.h>
#include <Library/ArmSmcLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "RecoveryGuard.h"
#include "../Fastboot/BootloaderConfig.h"
extern EFI_GUID gP13001LBootInfoHobGuid;
#define HC 0x11270000U
STATIC MTK_GUARD_STATE mGuard;
STATIC UINT32 R(UINT32 O) {return MmioRead32(HC+O);}
STATIC VOID W(UINT32 O,UINT32 V) {MmioWrite32(HC+O,V);__asm__ volatile("dsb sy" ::: "memory");}
STATIC MTK_U32 GuardRead(MTK_U64 A,VOID *C) {(VOID)C;return MmioRead32((UINTN)A);}
STATIC VOID GuardWrite(MTK_U64 A,MTK_U32 V,VOID *C) {(VOID)C;MmioWrite32((UINTN)A,V);__asm__ volatile("dsb sy" ::: "memory");}
STATIC BOOLEAN Wait(UINT32 O,UINT32 Mask,UINT32 Value,UINTN Polls) {
  while (Polls--) {if ((R(O)&Mask)==Value) return TRUE;gBS->Stall(100);}
  return FALSE;
}
STATIC EFI_STATUS Board(VOID) {
  VOID *Hob=GetFirstGuidHob(&gP13001LBootInfoHobGuid);CONST MTK_BOOT_INFO *I;
  CONST VOID *F;INT32 N,L;CONST fdt32_t *P;P13001L_BOOTLOADER_CONFIG C;EFI_STATUS S;
  if (Hob==NULL || GET_GUID_HOB_DATA_SIZE(Hob)!=sizeof(*I)) return EFI_NOT_FOUND;
  I=GET_GUID_HOB_DATA(Hob);
  if (I->Magic!=MTK_BOOT_INFO_MAGIC || I->Version!=MTK_BOOT_INFO_VERSION || I->Size!=sizeof(*I)) return EFI_COMPROMISED_DATA;
  F=(CONST VOID *)(UINTN)I->FdtAddress;S=ReadBootloaderConfig(F,I->FdtSize,&C);if (EFI_ERROR(S)) return S;
  if (fdt_node_check_compatible(F,0,"mediatek,MT6789")) return EFI_UNSUPPORTED;
  N=fdt_path_offset(F,"/soc/ufshci@11270000");
  if (N<0 || fdt_node_check_compatible(F,N,"mediatek,mt8183-ufshci")) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,N,"reg",&L);
  if (P==NULL || L!=16 || fdt32_to_cpu(P[0]) || fdt32_to_cpu(P[1])!=HC ||
      fdt32_to_cpu(P[2]) || fdt32_to_cpu(P[3])!=0x2300) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}
STATIC EFI_STATUS DeviceReset(UINTN High) {
  ARM_SMC_ARGS A;
  ZeroMem(&A,sizeof(A));A.Arg0=0xc2000276;A.Arg1=2;A.Arg2=High;
  ArmCallSmc(&A);
  Print(L"UFS reset HIGH=%u SMC result %lx %lx\r\n",High,A.Arg0,A.Arg1);
  return A.Arg0==0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}
EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_STATUS S;UINT32 Ie,Run,TmRun,Base,High,TmBase,TmHigh;BOOLEAN Active=FALSE;
  (VOID)Image;(VOID)Table;
  S=Board();if (EFI_ERROR(S)) return S;
  if (R(8)!=0x200 || !(R(0x34)&1) || R(0x58) || R(0x78)) return EFI_NOT_READY;
  Print(L"P13001L UFS reset/link probe: no media commands, no DMA.\r\n");
  if (!MtkGuardArm(&mGuard,31,GuardRead,GuardWrite,NULL)) return EFI_DEVICE_ERROR;
  Ie=R(0x24);Run=R(0x60);TmRun=R(0x80);Base=R(0x50);High=R(0x54);TmBase=R(0x70);TmHigh=R(0x74);
  Print(L"BEFORE HCS %08x HCE %x IS %08x PA %08x DL %08x\r\n",R(0x30),R(0x34),R(0x20),R(0x38),R(0x3c));
  W(0x24,0);W(0x60,0);W(0x80,0);W(0x34,0);
  if (!Wait(0x34,1,0,1000)) {S=EFI_TIMEOUT;goto Done;}
  S=DeviceReset(0);if (EFI_ERROR(S)) goto Done;
  gBS->Stall(15);
  S=DeviceReset(1);if (EFI_ERROR(S)) goto Done;
  gBS->Stall(15000);
  W(0x34,1);
  if (!Wait(0x34,1,1,10000) || !Wait(0x30,8,8,10000)) {S=EFI_TIMEOUT;goto Done;}
  W(0x20,0x400);W(0x94,0);W(0x98,0);W(0x9c,0);W(0x90,0x16);
  if (!Wait(0x20,0x400,0x400,10000)) {S=EFI_TIMEOUT;goto Done;}
  Print(L"LINK STARTUP result %08x HCS %08x IS %08x\r\n",R(0x98),R(0x30),R(0x20));
  if ((R(0x98)&255) || !(R(0x30)&1)) {S=EFI_DEVICE_ERROR;goto Done;}
  W(0x20,0x400);
  W(0x50,Base);W(0x54,High);W(0x70,TmBase);W(0x74,TmHigh);
  W(0x60,Run);W(0x80,TmRun);W(0x24,Ie);Active=TRUE;S=EFI_SUCCESS;
Done:
  Print(L"AFTER HCS %08x HCE %x IS %08x PA %08x DL %08x\r\n",R(0x30),R(0x34),R(0x20),R(0x38),R(0x3c));
  if (!Active) {W(0x24,0);W(0x60,0);W(0x80,0);W(0x34,0);}
  if (!MtkGuardDisarm(&mGuard,GuardRead,GuardWrite,NULL)) return EFI_DEVICE_ERROR;
  Print(L"UFS link probe %r; %s; watchdog disarmed.\r\n",S,
    Active ? L"inherited request-list registers restored, device link reinitialized" :
             L"controller disabled; reboot through LK before another attempt");
  return S;
}
