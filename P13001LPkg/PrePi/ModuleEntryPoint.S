/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <AsmMacroIoLibV8.h>
#include "BootLayout.h"
.text
.align 3
GCC_ASM_EXPORT (_ModuleEntryPoint)
GCC_ASM_IMPORT (P13001LCEntryPoint)
GCC_ASM_IMPORT (MtkTraceException)
_ModuleEntryPoint:
  mov x20, x0
  bl ArmDisableInterrupts
  bl ArmDisableCachesAndMmu
  bl ArmInvalidateInstructionCache
  bl ArmInvalidateTlb
  ldr x0, =P13001L_VECTOR_BASE
  adr x1, _Exception
  /* Literal-load plus branch in each vector slot avoids a limited-range B. */
  ldr x2, =0xd61f020058000050
  mov x3, #0
1:
  str x2, [x0, x3]
  add x4, x3, #8
  str x1, [x0, x4]
  add x3, x3, #0x80
  cmp x3, #0x800
  b.ne 1b
  msr vbar_el1, x0
  mrs x1, CurrentEl
  cmp x1, #8
  b.ne 2f
  msr vbar_el2, x0
2:
  mrs x0, cpacr_el1
  orr x0, x0, #0x300000
  msr cpacr_el1, x0
  ldr x0, =(P13001L_STACK_BASE + P13001L_STACK_SIZE)
  mov sp, x0
  mov x0, x20
  bl P13001LCEntryPoint
_Exception:
  msr daifset, #0xf
  mrs x3, CurrentEL
  cmp x3, #8
  b.eq 3f
  mrs x0, esr_el1
  mrs x1, elr_el1
  mrs x2, far_el1
  b 4f
3:
  mrs x0, esr_el2
  mrs x1, elr_el2
  mrs x2, far_el2
4:
  bl MtkTraceException
5:
  wfe
  b 5b
