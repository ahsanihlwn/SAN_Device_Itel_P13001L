/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Run after ArmGicDxe has disabled sources/installed IRQ handling, and before
 * TimerDxe. The upstream GIC EOI routine assumes
 * combined priority-drop/deactivation; explicitly establish that contract.
 * Only the boot CPU's non-secure physical timer PPI is reset here.
 */
#include <Uefi.h>
#include <Library/ArmGicLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include "../../Include/GicHandoff.h"
#include "BootInfo.h"
#include "BootLayout.h"

STATIC EFI_GUID mHandoffGuid = P13001L_GIC_HANDOFF_GUID;
STATIC P13001L_GIC_HANDOFF mHandoff;

STATIC UINTN FindRedistributor(UINTN Base, UINT64 Mpidr) {
  UINT64 Type;
  UINTN Cursor;
  UINT32 Affinity = (UINT32)(Mpidr & 0x00ffffff) |
                    (UINT32)((Mpidr >> 8) & 0xff000000);
  for (Cursor = Base; Cursor - Base < 0x200000; ) {
    Type = MmioRead64(Cursor + 8);
    if ((UINT32)(Type >> 32) == Affinity) return Cursor;
    if (Type & BIT4) break;
    Cursor += (Type & BIT1) ? 0x40000 : 0x20000;
  }
  return 0;
}

EFI_STATUS EFIAPI GicHandoffEntry(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  UINT64 El, Sre, Daif, Mpidr, Control, Updated, TimerControl;
  UINTN Dist, Redist, Sgi, Poll;
  UINT32 Mask, Active, Pending;
  EFI_STATUS Status = EFI_SUCCESS;
  CONST MTK_BOOT_INFO *Info = (CONST VOID *)(UINTN)P13001L_INFO_BASE;
  (VOID)ImageHandle; (VOID)SystemTable;
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  MTK_BOOT_STAGE(Info,30);
  Dist = (UINTN)PcdGet64(PcdGicDistributorBase);
  Redist = (UINTN)PcdGet64(PcdGicRedistributorsBase);
  if (!((Dist == 0x0c000000 && Redist == 0x0c040000) ||
        (Dist == 0x08000000 && Redist == 0x080a0000)) ||
      PcdGet32(PcdArmArchTimerIntrNum) != 30) return EFI_UNSUPPORTED;
  __asm__ volatile("mrs %0, CurrentEL" : "=r"(El));
  if (El != 4 && El != 8) return EFI_UNSUPPORTED;
  if (ArmGicGetSupportedArchRevision() != ARM_GIC_ARCH_REVISION_3) return EFI_UNSUPPORTED;
  __asm__ volatile("mrs %0, icc_sre_el1" : "=r"(Sre));
  if (!(Sre & 1)) return EFI_UNSUPPORTED;
  __asm__ volatile("mrs %0, mpidr_el1" : "=r"(Mpidr));
  Redist = FindRedistributor(Redist,Mpidr);
  if (Redist == 0) return EFI_NOT_FOUND;
  MTK_BOOT_STAGE(Info,31);
  Sgi = Redist + 0x10000;
  Mask = BIT30;
  __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb" : "=r"(Daif) :: "memory");
  MTK_BOOT_STAGE(Info,32);
  __asm__ volatile("mrs %0, icc_ctlr_el1" : "=r"(Control));
  MTK_BOOT_STAGE(Info,33);
  __asm__ volatile("mrs %0, cntp_ctl_el0" : "=r"(TimerControl));
  Active = MmioRead32(Sgi + 0x300);
  Pending = MmioRead32(Sgi + 0x200);
  mHandoff.Version = 1;
  mHandoff.Size = sizeof(mHandoff);
  mHandoff.ControlBefore = Control;
  mHandoff.ActiveBefore = Active;
  mHandoff.PendingBefore = Pending;
  DEBUG((DEBUG_INFO,"P13001L GIC handoff: ICC_CTLR %lx CNTP_CTL %lx ACTIVE %08x PENDING %08x\n",
         Control,TimerControl,Active,Pending));

  // Stop this level source before discarding its inherited pending/active state.
  // TimerDxe will program a fresh compare value and enable it later.
  __asm__ volatile("msr cntp_ctl_el0, xzr\n\tisb" ::: "memory");
  MTK_BOOT_STAGE(Info,34);
  MmioWrite32(Sgi + 0x180,Mask); // ICENABLER0, write-one-to-clear
  for (Poll = 0; Poll < 1000000; ++Poll)
    if (!(MmioRead32(Redist) & BIT3)) break; // GICR_CTLR.RWP
  if (Poll == 1000000) { Status = EFI_TIMEOUT; goto Done; }
  MTK_BOOT_STAGE(Info,35);
  __asm__ volatile("dsb sy" ::: "memory");
  MmioWrite32(Sgi + 0x380,Mask); // ICACTIVER0: only physical timer PPI 30
  MmioWrite32(Sgi + 0x280,Mask); // ICPENDR0
  __asm__ volatile("dsb sy" ::: "memory");

  MTK_BOOT_STAGE(Info,36);
  Updated = Control & ~(UINT64)BIT1; // ICC_CTLR_EL1.EOImode = combined EOI
  __asm__ volatile("msr icc_ctlr_el1, %0\n\tisb" :: "r"(Updated) : "memory");
  MTK_BOOT_STAGE(Info,37);
  __asm__ volatile("mrs %0, icc_ctlr_el1" : "=r"(Updated));
  Active = MmioRead32(Sgi + 0x300);
  Pending = MmioRead32(Sgi + 0x200);
  if ((Updated & BIT1) || (Active & Mask) || (Pending & Mask)) Status = EFI_DEVICE_ERROR;
  mHandoff.ControlAfter = Updated;
  mHandoff.ActiveAfter = Active;
  mHandoff.PendingAfter = Pending;
  DEBUG((DEBUG_INFO,"P13001L GIC handoff: combined CTLR %lx ACTIVE %08x PENDING %08x (%r)\n",
         Updated,Active,Pending,Status));
Done:
  __asm__ volatile("msr daif, %0\n\tisb" :: "r"(Daif) : "memory");
  if (!EFI_ERROR(Status))
    Status = SystemTable->BootServices->InstallConfigurationTable(&mHandoffGuid,&mHandoff);
  MTK_BOOT_STAGE(Info,38);
  return Status;
}
