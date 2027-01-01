/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/IoLib.h>
#include "UsbBoardQmuIdle.h"
static int valid(P13_BOARD_QMU_IDLE *s) {
 if (!s || !s->Open || s->Fault || !s->ExclusiveAndQuiescent ||
     s->ExclusiveAndQuiescent(s->Context)!=1) { if(s) s->Fault=TRUE; return 0; }
 return 1;
}
EFI_STATUS P13BoardQmuIdleOpen(P13_BOARD_QMU_IDLE *s, CONST VOID *fdt, UINT32 size,
 VOID *context, int (*guard)(VOID *)) {
 EFI_STATUS status;
 if(!s || !fdt || !size || !guard || s->Open || s->Fault) return EFI_INVALID_PARAMETER;
 status=UsbReadBoard(fdt,size,&s->Board); if(EFI_ERROR(status)) return status;
 s->Context=context; s->ExclusiveAndQuiescent=guard; s->Open=TRUE;
 return valid(s)?EFI_SUCCESS:EFI_NOT_READY;
}
int P13BoardQmuIdleCheck(VOID *context) {
 P13_BOARD_QMU_IDLE *s=context; UINTN ep, qmu; UINT32 before,after;
 if(!valid(s)) return 0;
 /* Shipped musb_qmu_init sets base = controller + 0x800.  Its
  * mtk_qmu_enable bounds ordinary queue allocation to 1..8, but the shipped
  * DMA flush stops every endpoint below the DT's num_eps=16. Check 1..15
  * in both directions. Stock musb_disable_q_all tests only TX bits 0..7
  * and RX bits 16..23 in +0x300. Other bits have unknown meaning: preserve
  * them, require a stable reading, and never claim their semantics. */
 qmu=s->Board.Controller+0x800U;
 before=MmioRead32(qmu+0x300U);
 if((before&0x00ff00ffU)!=0 || !valid(s)) goto fault;
 for(ep=1;ep<16;ep++) {
  if((MmioRead16(qmu+ep*0x10U)&0x8000U)!=0 || !valid(s)) goto fault;
  if((MmioRead16(qmu+0x1f0U+ep*0x10U)&0x8000U)!=0 || !valid(s)) goto fault;
 }
 after=MmioRead32(qmu+0x300U);
 if(after!=before || (after&0x00ff00ffU)!=0 || !valid(s)) goto fault;
 return 1;
fault: s->Fault=TRUE; return 0;
}
