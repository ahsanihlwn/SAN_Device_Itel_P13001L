/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Bring-up idle policy, scoped to this board's CpuDxe. A polled UART cannot
 * wake WFI while its interrupts are disabled and timer delivery is unproven.
 * Keep WaitForEvent checking its input producers until interrupt bring-up.
 */
#include <Base.h>
#include <Library/CpuLib.h>

VOID EFIAPI CpuSleep(VOID) {
  UINTN I;
  for (I = 0; I < 256; ++I) __asm__ volatile("yield" ::: "memory");
}

/* Preserve the standard AArch64 BaseCpuLib TLB invalidation semantics. */
VOID EFIAPI CpuFlushTlb(VOID) {
  __asm__ volatile("tlbi vmalle1\n\tdsb sy\n\tisb" ::: "memory");
}
