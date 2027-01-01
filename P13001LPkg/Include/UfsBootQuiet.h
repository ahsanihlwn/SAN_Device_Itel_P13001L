/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_UFS_BOOT_QUIET_H
#define P13001L_UFS_BOOT_QUIET_H

#include <Protocol/LoadedImage.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define P13001L_UFS_QUIET_OPTION L"--p13001l-boot-quiet"

STATIC inline BOOLEAN
P13001LUfsQuietRequested (EFI_HANDLE Image)
{
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_STATUS Status;

  Status = gBS->HandleProtocol (Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  return (BOOLEAN)(!EFI_ERROR (Status) && Loaded != NULL &&
                   Loaded->LoadOptions != NULL &&
                   Loaded->LoadOptionsSize == sizeof (P13001L_UFS_QUIET_OPTION) &&
                   CompareMem (Loaded->LoadOptions, P13001L_UFS_QUIET_OPTION,
                               sizeof (P13001L_UFS_QUIET_OPTION)) == 0);
}
#endif
