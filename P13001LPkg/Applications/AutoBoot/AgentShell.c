/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Protocol/DevicePath.h>
extern EFI_GUID gUefiShellFileGuid;

/* Use the already registered Shell boot option, preserving its device path. */
EFI_STATUS SanAgentStartShell(VOID) {
  EFI_BOOT_MANAGER_LOAD_OPTION *Options; EFI_DEVICE_PATH_PROTOCOL *Node;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *Fv; EFI_STATUS Result=EFI_NOT_FOUND;
  UINTN Count=0, I;
  Options=EfiBootManagerGetLoadOptions(&Count,LoadOptionTypeBoot);
  if (Options==NULL) return EFI_NOT_FOUND;
  for (I=0; I<Count; I++) {
    Node=Options[I].FilePath;
    if (Node==NULL || !IsDevicePathValid(Node,0)) continue;
    while (!IsDevicePathEnd(Node)) {
      if (DevicePathType(Node)==MEDIA_DEVICE_PATH &&
          DevicePathSubType(Node)==MEDIA_PIWG_FW_FILE_DP &&
          DevicePathNodeLength(Node)==sizeof(*Fv)) {
        Fv=(MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Node;
        if (CompareGuid(&Fv->FvFileName,&gUefiShellFileGuid)) {
          EfiBootManagerBoot(&Options[I]); Result=Options[I].Status; goto Done;
        }
      }
      Node=NextDevicePathNode(Node);
    }
  }
Done:
  EfiBootManagerFreeLoadOptions(Options,Count);
  return Result;
}
