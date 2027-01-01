/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * CPU protocol publication makes DXE start unmasking IRQs. Keep them masked
 * until GIC handler registration AND inherited timer/EOI cleanup have finished.
 * No services, allocation or new events are called from this TPL primitive.
 */
#include <Uefi.h>
#include <Library/ArmLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include "GicHandoff.h"
#include "IrqGate.h"
STATIC BOOLEAN mReady;
VOID EFIAPI P13001LDeferredEnableInterrupts(VOID) {
  EFI_GUID Guid=P13001L_GIC_HANDOFF_GUID;
  CONST P13001L_GIC_HANDOFF *Handoff;UINTN I;
  if (!mReady && gST!=NULL && gST->ConfigurationTable!=NULL && gST->NumberOfTableEntries<=1024) {
    for (I=0;I<gST->NumberOfTableEntries;++I) {
      if (!CompareGuid(&Guid,&gST->ConfigurationTable[I].VendorGuid)) continue;
      Handoff=gST->ConfigurationTable[I].VendorTable;
      if (Handoff!=NULL && Handoff->Version==1 && Handoff->Size==sizeof(*Handoff) &&
          !(Handoff->ControlAfter&2) && !(Handoff->ActiveAfter&(1U<<30)) &&
          !(Handoff->PendingAfter&(1U<<30))) mReady=TRUE;
      break;
    }
  }
  if (mReady) ArmEnableInterrupts();
}
