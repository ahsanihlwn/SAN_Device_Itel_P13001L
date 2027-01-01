/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "BootLayout.h"
.section .head, "ax"
.global _Head
_Head:
  b _Start
  .long 0
  /* Match the supplied GKI Image placement: offset zero, 4 KiB pages. */
  .quad 0
  .quad _Payload - _Head + P13001L_FD_SIZE
  .quad 0xa
  .quad 0, 0, 0
  .ascii "ARM\x64"
  .long 0
_Start:
  /* Capture LK's entry mask, then keep asynchronous exceptions masked until
     DXE installs its own handlers and explicitly enables interrupts. */
  mrs x9, daif
  msr daifset, #0xf
  /* LK enters with its finalized FDT in x0. Keep that argument intact. */
  adr x1, _ShimStackTop
  mov sp, x1
  adr x5, _ShimVectors
  msr vbar_el1, x5
  mrs x6, CurrentEL
  cmp x6, #8
  b.ne 2f
  msr vbar_el2, x5
2:
  isb
  adr x1, _Payload
  ldr x2, =P13001L_FD_SIZE
  adr x3, _Head
  ldr x4, =(_Payload - _Head + P13001L_FD_SIZE)
  mov x5, x9
  bl BootShimMain
1:
  wfe
  b 1b

.section .text, "ax"
.balign 2048
_ShimVectors:
.rept 16
  b _ShimException
  .balign 128
.endr
_ShimException:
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

.section .shimstack, "aw"
.balign 16
  .space 0x10000
_ShimStackTop:

.section .note.GNU-stack, "", %progbits
