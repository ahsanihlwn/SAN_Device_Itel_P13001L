/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Early protocol milestones; no hardware initialization is performed here.
 */
#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/Cpu.h>
#include <Protocol/HardwareInterrupt.h>
#include <Protocol/Timer.h>
#include <Protocol/Runtime.h>
#include <Protocol/VariableWrite.h>
#include "BootInfo.h"

extern EFI_GUID gP13001LBootInfoHobGuid;
typedef struct {
  EFI_GUID *Guid;
  UINT32 Stage;
  CONST CHAR8 *Name;
  EFI_EVENT Event;
  VOID *Registration;
  BOOLEAN Seen;
} WATCH;
STATIC WATCH mWatch[] = {
  {&gEfiRuntimeArchProtocolGuid,21,"runtime architecture",NULL,NULL,FALSE},
  {&gEfiCpuArchProtocolGuid,22,"CPU architecture",NULL,NULL,FALSE},
  {&gHardwareInterruptProtocolGuid,23,"GIC hardware interrupt",NULL,NULL,FALSE},
  {&gEfiTimerArchProtocolGuid,24,"architectural timer",NULL,NULL,FALSE},
  {&gEfiVariableWriteArchProtocolGuid,25,"variable write",NULL,NULL,FALSE}
};
STATIC CONST MTK_BOOT_INFO *mInfo;
STATIC UINT32 mLastStage;

STATIC VOID EFIAPI ProtocolReady(EFI_EVENT Event, VOID *Context) {
  WATCH *Watch = Context;
  VOID *Interface;
  if (Watch->Seen || EFI_ERROR(gBS->LocateProtocol(Watch->Guid,NULL,&Interface))) return;
  Watch->Seen = TRUE;
  mLastStage = Watch->Stage;
  MTK_BOOT_STAGE(mInfo,Watch->Stage);
  DEBUG((DEBUG_INFO,"P13001L boot progress %u: %a protocol published\n",Watch->Stage,Watch->Name));
  gBS->CloseEvent(Event); Watch->Event = NULL;
}

EFI_STATUS EFIAPI BootProgressEntry(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  VOID *Hob;
  EFI_STATUS Status;
  UINTN I, J;
  (VOID)ImageHandle; (VOID)SystemTable;
  Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*mInfo)) return EFI_NOT_FOUND;
  mInfo = GET_GUID_HOB_DATA(Hob);
  if (mInfo->Magic != MTK_BOOT_INFO_MAGIC || mInfo->Version != MTK_BOOT_INFO_VERSION ||
      mInfo->Size != sizeof(*mInfo)) return EFI_COMPROMISED_DATA;
  mLastStage = 20;
  MTK_BOOT_STAGE(mInfo,20);
  DEBUG((DEBUG_INFO,"P13001L boot progress 20: early DXE observer entered\n"));
  for (I = 0; I < sizeof(mWatch)/sizeof(mWatch[0]); ++I) {
    Status = gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,ProtocolReady,&mWatch[I],&mWatch[I].Event);
    if (!EFI_ERROR(Status))
      Status = gBS->RegisterProtocolNotify(mWatch[I].Guid,mWatch[I].Event,&mWatch[I].Registration);
    if (EFI_ERROR(Status)) {
      for (J = 0; J <= I; ++J)
        if (mWatch[J].Event != NULL) { gBS->CloseEvent(mWatch[J].Event); mWatch[J].Event = NULL; }
      return Status;
    }
    gBS->SignalEvent(mWatch[I].Event);
  }
  return EFI_SUCCESS;
}
