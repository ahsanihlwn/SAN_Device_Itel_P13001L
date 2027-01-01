/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Reuse upstream CpuDxe intact. Only its enable-IRQ primitive is deferred;
 * the remaining CPU/MMU/exception code and upstream sources are unchanged.
 */
#include <Uefi.h>
#include <Library/ArmLib.h>
#include "../../../../../Common/edk2/ArmPkg/Drivers/CpuDxe/CpuDxe.h"
#include "IrqGate.h"
#define MTK_BOOTINFO_EDK2
#include "BootInfo.h"
#include "BootLayout.h"
STATIC CONST MTK_BOOT_INFO *mBootInfo=(CONST VOID *)(UINTN)P13001L_INFO_BASE;
STATIC VOID P13001LSyncCacheConfig(EFI_CPU_ARCH_PROTOCOL *Cpu) {
  MTK_BOOT_STAGE(mBootInfo,42);
  MtkTraceText("P13001L CPU: protocol callbacks returned; syncing GCD\n");
  SyncCacheConfig(Cpu);
  MTK_BOOT_STAGE(mBootInfo,43);
  MtkTraceText("P13001L CPU: GCD sync completed\n");
}
#define ArmEnableInterrupts P13001LDeferredEnableInterrupts
#define SyncCacheConfig P13001LSyncCacheConfig
#define CpuDxeInitialize P13001LOriginalCpuInitialize
#include "../../../../../Common/edk2/ArmPkg/Drivers/CpuDxe/CpuDxe.c"
#undef CpuDxeInitialize
#undef SyncCacheConfig
#undef ArmEnableInterrupts
EFI_STATUS EFIAPI CpuDxeInitialize(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_STATUS Status;
  MTK_BOOT_STAGE(mBootInfo,40);MtkTraceText("P13001L CPU: entry with IRQ gate closed\n");
  Status=P13001LOriginalCpuInitialize(Image,Table);
  MTK_BOOT_STAGE(mBootInfo,44);MtkTraceText("P13001L CPU: initialized\n");
  return Status;
}
