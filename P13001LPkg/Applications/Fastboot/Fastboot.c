/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Ask the existing LK bootloader to enter fastboot. Does not flash storage.
 */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/ShellParameters.h>
#include "BootInfo.h"
#include "BootloaderConfig.h"

extern EFI_GUID gP13001LBootInfoHobGuid;

EFI_STATUS EFIAPI UefiMain(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  EFI_SHELL_PARAMETERS_PROTOCOL *Args = NULL;
  P13001L_BOOTLOADER_CONFIG Config;
  CONST MTK_BOOT_INFO *Info;
  VOID *Hob;
  UINT32 Original, Updated, Current;
  BOOLEAN CheckOnly = FALSE;
  EFI_STATUS Status;
  (VOID)SystemTable;
  Status = gBS->HandleProtocol(ImageHandle,&gEfiShellParametersProtocolGuid,(VOID **)&Args);
  if (!EFI_ERROR(Status) && Args != NULL && Args->Argc > 1) {
    if (Args->Argc == 2 && (StrCmp(Args->Argv[1],L"-?") == 0 || StrCmp(Args->Argv[1],L"--help") == 0)) {
      Print(L"fastboot [--check]\r\nReboot P13001L into its LK fastboot bootloader.\r\n");
      Print(L"--check validates the device-tree contract without register writes or reboot.\r\n");
      return EFI_SUCCESS;
    }
    if (Args->Argc != 2 || StrCmp(Args->Argv[1],L"--check") != 0) return EFI_INVALID_PARAMETER;
    CheckOnly = TRUE;
  }
  Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  Status = ReadBootloaderConfig((CONST VOID *)(UINTN)Info->FdtAddress,Info->FdtSize,&Config);
  if (EFI_ERROR(Status)) {
    Print(L"P13001L bootloader reboot unavailable: device-tree contract %r\r\n",Status);
    return Status;
  }
  Print(L"P13001L bootloader marker: %lx mask %08x value %08x\r\n",
        (UINT64)Config.Address,Config.Mask,Config.Value);
  if (CheckOnly) {
    Print(L"CHECK PASS: no register writes; no reboot.\r\n");
    return EFI_SUCCESS;
  }
  Print(L"Rebooting to LK fastboot...\r\n");
  Original = MmioRead32(Config.Address);
  Updated = BootloaderMarker(Original,&Config);
  MmioWrite32(Config.Address,Updated);
  __asm__ volatile("dsb sy" ::: "memory");
  Current = MmioRead32(Config.Address);
  if ((Current & Config.Mask) == Config.Value) {
    gRT->ResetSystem(EfiResetCold,EFI_SUCCESS,0,NULL);
  }
  // If the marker did not stick or reset returned, undo only our mode bits.
  Current = MmioRead32(Config.Address);
  MmioWrite32(Config.Address,(Current & ~Config.Mask) | (Original & Config.Mask));
  __asm__ volatile("dsb sy" ::: "memory");
  Print(L"Bootloader reboot failed; previous mode bits restored.\r\n");
  return EFI_DEVICE_ERROR;
}
