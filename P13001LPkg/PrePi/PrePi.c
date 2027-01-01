/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiPei.h>
#include <Pi/PiBootMode.h>
#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/PrePiLib.h>
#include <Library/PrePiHobListPointerLib.h>
#include <Library/SerialPortLib.h>
#include "BootInfo.h"
#include "BootLayout.h"

extern EFI_GUID gP13001LBootInfoHobGuid;
UINT64 mSystemMemoryEnd = 0x23fffffffULL;
VOID EFIAPI ProcessLibraryConstructorList(VOID);
EFI_STATUS EFIAPI MemoryPeim(EFI_PHYSICAL_ADDRESS UefiMemoryBase, UINT64 UefiMemorySize);

VOID EFIAPI P13001LCEntryPoint(CONST MTK_BOOT_INFO *Info) {
  EFI_STATUS Status;
  EFI_HOB_HANDOFF_INFO_TABLE *HobList;
  MTK_BOOT_STAGE(Info, 7);
  SerialPortInitialize();
  MtkTraceText("P13001L SEC: entered\n");
  if ((UINTN)Info != P13001L_INFO_BASE ||
      MtkValidateBootRegion(Info, P13001L_FD_BASE, P13001L_WINDOW_SIZE) != MtkBootSuccess) CpuDeadLoop();
  /* Preserve stock watchdog programming apart from disabling its timeout. */
  *(volatile UINT32 *)(UINTN)0x10007000 = 0x22000000;
  ArmEnableVFP();
  if (ArmReadCurrentEL() == AARCH64_EL2) {
    ArmWriteHcr(ARM_HCR_TGE);
    ArmWriteCntHctl(CNTHCTL_EL2_EL1PCTEN | CNTHCTL_EL2_EL1PCEN);
  }
  HobList = HobConstructor((VOID *)(UINTN)P13001L_POOL_BASE, P13001L_POOL_SIZE,
                           (VOID *)(UINTN)P13001L_POOL_BASE,
                           (VOID *)(UINTN)(P13001L_POOL_BASE + P13001L_POOL_SIZE));
  PrePeiSetHobList(HobList);
  MTK_BOOT_STAGE(Info, 8);
  MtkTraceText("P13001L SEC: configuring memory and MMU\n");
  Status = MemoryPeim(P13001L_POOL_BASE, P13001L_POOL_SIZE);
  if (EFI_ERROR(Status)) CpuDeadLoop();
  MTK_BOOT_STAGE(Info, 9);
  MtkTraceText("P13001L SEC: memory and MMU ready\n");
  BuildStackHob(P13001L_STACK_BASE, P13001L_STACK_SIZE);
  BuildCpuHob(ArmGetPhysicalAddressBits(), PcdGet8(PcdPrePiCpuIoSize));
  SetBootMode(BOOT_WITH_DEFAULT_SETTINGS);
  BuildFvHob(PcdGet64(PcdFvBaseAddress), PcdGet32(PcdFvSize));
  BuildGuidDataHob(&gP13001LBootInfoHobGuid, (VOID *)Info, sizeof(*Info));
  ProcessLibraryConstructorList();
  DEBUG((DEBUG_INFO, "P13001L: LK FDT=%lx, banks=%u, reservations=%u\n",
          Info->FdtAddress, Info->MemoryCount, Info->ReservedCount));
  MTK_BOOT_STAGE(Info, 10);
  Status = DecompressFirstFv();
  if (EFI_ERROR(Status)) CpuDeadLoop();
  MtkTraceText("P13001L SEC: FV decompressed, loading DXE\n");
  MTK_BOOT_STAGE(Info, 11);
  Status = LoadDxeCoreFromFv(NULL, 0);
  DEBUG((DEBUG_ERROR, "P13001L: DXE returned %r\n", Status));
  CpuDeadLoop();
}
