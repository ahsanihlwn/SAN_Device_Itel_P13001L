/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * P13001L's volatile UEFI variable store recreates BootOrder on every boot.
 * This application is the first boot option and reconstructs only the proven
 * read-only path to the nested Windows ESP.  It never formats, writes, or
 * exposes a writable Block I/O device.  Returning an error deliberately lets
 * BDS try its Shell fallback.
 */
#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/SanISplashLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/ShellParameters.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/BlockIo.h>
#include "BootInfo.h"
#include "UfsBootQuiet.h"
#include "AgentRequest.h"
#include "GpuDvfsHandoff.h"

extern EFI_GUID gP13001LBootInfoHobGuid;

#define P13_PWRAP_BASE          0x10026000U
#define P13_PWRAP_SWINF2_CMD    0x880U
#define P13_PWRAP_SWINF2_RDATA  0x894U
#define P13_PWRAP_SWINF2_VCLR   0x8A4U
#define P13_PWRAP_SWINF2_STAT   0x8A8U
#define P13_MT6366_TOPSTATUS    0x0028U
#define P13_PMIC_VOLDOWN_BIT    0x0008U /* Active-low: 0 = Volume Down pressed */

STATIC BOOLEAN mAgentShellRequested;
STATIC BOOLEAN mVolDownSetupRequested;
STATIC BOOLEAN mPwrapChecked;
STATIC BOOLEAN mPwrapSafe;

STATIC EFI_GUID mUfsWakeFileGuid =
  { 0x3ee3cbf2, 0x890b, 0x433b, { 0xb2, 0xe9, 0x1a, 0x17, 0xa8, 0x23, 0x85, 0x11 } };
STATIC EFI_GUID mUfsProfileFileGuid =
  { 0x7b3d8b57, 0x2e16, 0x42c2, { 0xbc, 0x5b, 0x33, 0xb6, 0x27, 0xbd, 0xbf, 0x6b } };
STATIC EFI_GUID mUfsAcpiFileGuid =
  { 0x569ae380, 0xd51c, 0x43b1, { 0x9b, 0x0c, 0x55, 0x46, 0x53, 0x41, 0x43, 0x50 } };
STATIC EFI_GUID mUfsReadFileGuid =
  { 0x8fc84170, 0xa12b, 0x4511, { 0x85, 0xaa, 0x67, 0x2d, 0xcc, 0x02, 0x45, 0x8f } };
STATIC EFI_GUID mUfsBlockFileGuid =
  { 0x5f7eaae8, 0xad72, 0x4ef9, { 0xa3, 0x11, 0x3e, 0x07, 0x5c, 0xd0, 0x02, 0xbe } };
STATIC EFI_GUID mUserdataViewFileGuid =
  { 0x347845e1, 0xa54d, 0x4d1e, { 0x91, 0xab, 0x50, 0x31, 0x33, 0x55, 0x44, 0x56 } };

STATIC
EFI_STATUS
CheckFreshStorage (
  VOID
  )
{
  /* Same controller path GUID published by UfsBlock. A second wake/reset
     must never run underneath a resident BlockIO driver after loader return. */
  EFI_GUID ControllerGuid =
    { 0xf7bbd8cb, 0x2dfa, 0x4092, { 0x90, 0xe8, 0x11, 0x27, 0x00, 0x00, 0x00, 0x02 } };
  EFI_HANDLE *Handles;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  EFI_STATUS Status;
  UINTN Count, Index;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (Status == EFI_NOT_FOUND) return EFI_SUCCESS;
  if (EFI_ERROR (Status)) return Status;
  Status = EFI_SUCCESS;
  for (Index = 0; Index < Count; ++Index) {
    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiDevicePathProtocolGuid, (VOID **)&Path)) &&
        (Path != NULL) && IsDevicePathValid (Path, 0) &&
        (DevicePathType (Path) == HARDWARE_DEVICE_PATH) &&
        (DevicePathSubType (Path) == HW_VENDOR_DP) &&
        (DevicePathNodeLength (Path) >= sizeof (VENDOR_DEVICE_PATH)) &&
        CompareGuid (&((VENDOR_DEVICE_PATH *)Path)->Guid, &ControllerGuid)) {
      Status = EFI_ALREADY_STARTED;
      break;
    }
  }
  FreePool (Handles);
  return Status;
}

STATIC
EFI_STATUS
StartFvPayload (
  IN EFI_HANDLE      Parent,
  IN CONST EFI_GUID  *FileGuid
  )
{
  EFI_HANDLE                         *Handles;
  EFI_FIRMWARE_VOLUME2_PROTOCOL     *Fv;
  EFI_STATUS                         Status;
  EFI_HANDLE                         Child;
  EFI_LOADED_IMAGE_PROTOCOL         *Loaded;
  VOID                               *Buffer;
  UINTN                              BufferSize;
  UINT32                             Authentication;
  UINTN                              Count;
  UINTN                              Index;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiFirmwareVolume2ProtocolGuid,
                  NULL,
                  &Count,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EFI_NOT_FOUND;
  for (Index = 0; Index < Count; ++Index) {
    if (EFI_ERROR (gBS->HandleProtocol (
                       Handles[Index],
                       &gEfiFirmwareVolume2ProtocolGuid,
                       (VOID **)&Fv
                       ))) {
      continue;
    }
    Buffer = NULL;
    BufferSize = 0;
    Authentication = 0;
    Status = Fv->ReadSection (
                   Fv,
                   (EFI_GUID *)FileGuid,
                   EFI_SECTION_PE32,
                   0,
                   &Buffer,
                   &BufferSize,
                   &Authentication
                   );
    if (EFI_ERROR (Status)) {
      continue;
    }
    Child = NULL;
    Status = gBS->LoadImage (FALSE, Parent, NULL, Buffer, BufferSize, &Child);
    FreePool (Buffer);
    if (EFI_ERROR (Status)) {
      break;
    }
    if (CompareGuid (FileGuid, &mUfsProfileFileGuid) ||
        CompareGuid (FileGuid, &mUfsReadFileGuid)) {
      Status = gBS->HandleProtocol (Child, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
      if (EFI_ERROR (Status) || Loaded == NULL) {
        gBS->UnloadImage (Child);
        if (!EFI_ERROR (Status)) Status = EFI_DEVICE_ERROR;
        break;
      }
      Loaded->LoadOptions = (VOID *)P13001L_UFS_QUIET_OPTION;
      Loaded->LoadOptionsSize = sizeof (P13001L_UFS_QUIET_OPTION);
    }
    if (CompareGuid (FileGuid, &gSanISetupUiFileGuid) && mAgentShellRequested) {
      Status = gBS->HandleProtocol (Child, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
      if (EFI_ERROR (Status) || Loaded == NULL) {
        gBS->UnloadImage (Child);
        if (!EFI_ERROR (Status)) Status = EFI_DEVICE_ERROR;
        break;
      }
      Loaded->LoadOptions = (VOID *)L"--agent-shell";
      Loaded->LoadOptionsSize = sizeof (L"--agent-shell");
    }
    Status = gBS->StartImage (Child, NULL, NULL);
    break;
  }
  FreePool (Handles);
  return Status;
}

/* BDS handles Delete during its timeout. During UFS preparation BDS is no
   longer polling, so inspect a bounded number of queued keys at stage
   boundaries. No check is possible once the OS loader has taken control. */
EFI_STATUS SanAgentStartShell (VOID);

STATIC BOOLEAN
PwrapWaitFsm (
  IN UINT32 Expected
  )
{
  UINTN Index;
  for (Index = 0; Index < 400; ++Index) {
    if (((MmioRead32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_STAT) >> 1) & 7U) == Expected) {
      return TRUE;
    }
    gBS->Stall (50);
  }
  return FALSE;
}

STATIC BOOLEAN
IsVolumeDownPressed (
  VOID
  )
{
  UINT16 Val1, Val2;
  if (!mPwrapChecked) {
    VOID *Hob = GetFirstGuidHob (&gP13001LBootInfoHobGuid);
    mPwrapChecked = TRUE;
    if (Hob != NULL && GET_GUID_HOB_DATA_SIZE (Hob) == sizeof (MTK_BOOT_INFO)) {
      CONST MTK_BOOT_INFO *Info = GET_GUID_HOB_DATA (Hob);
      if (Info->Magic == MTK_BOOT_INFO_MAGIC &&
          Info->Version == MTK_BOOT_INFO_VERSION &&
          Info->Size == sizeof (*Info)) {
        mPwrapSafe = TRUE;
      }
    }
  }
  if (!mPwrapSafe) {
    return FALSE;
  }
  /* Read MT6366 TOPSTATUS (0x0028) twice with 2ms debounce; zero PMIC writes. */
  if (!PwrapWaitFsm (0U)) return FALSE;
  MmioWrite32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_CMD, P13_MT6366_TOPSTATUS);
  __asm__ volatile ("dsb sy" ::: "memory");
  if (!PwrapWaitFsm (6U)) return FALSE;
  Val1 = (UINT16)(MmioRead32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_RDATA) & 0xFFFFU);
  MmioWrite32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_VCLR, 1U);
  __asm__ volatile ("dsb sy" ::: "memory");
  if (!PwrapWaitFsm (0U)) return FALSE;
  if ((Val1 & P13_PMIC_VOLDOWN_BIT) != 0U) {
    return FALSE;
  }
  gBS->Stall (2000);
  MmioWrite32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_CMD, P13_MT6366_TOPSTATUS);
  __asm__ volatile ("dsb sy" ::: "memory");
  if (!PwrapWaitFsm (6U)) return FALSE;
  Val2 = (UINT16)(MmioRead32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_RDATA) & 0xFFFFU);
  MmioWrite32 (P13_PWRAP_BASE + P13_PWRAP_SWINF2_VCLR, 1U);
  __asm__ volatile ("dsb sy" ::: "memory");
  (VOID)PwrapWaitFsm (0U);
  return (BOOLEAN)((Val2 & P13_PMIC_VOLDOWN_BIT) == 0U);
}

STATIC SAN_AGENT_REQUEST mAgentRequest;
STATIC
BOOLEAN
SetupRequested (
  VOID
  )
{
  EFI_INPUT_KEY Key;
  UINTN Index;
  if (IsVolumeDownPressed ()) {
    mVolDownSetupRequested = TRUE;
    return TRUE;
  }
  if (gST->ConIn == NULL || gST->ConIn->ReadKeyStroke == NULL) return FALSE;
  for (Index = 0; Index < 32; ++Index) {
    if (EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) break;
    if (Key.ScanCode == SCAN_DELETE) return TRUE;
    if (Key.ScanCode == 0 && SanAgentFeed (&mAgentRequest, Key.UnicodeChar)) {
      mAgentShellRequested = TRUE;
      return TRUE;
    }
  }
  return FALSE;
}

STATIC
EFI_STATUS
OpenSetupIfRequested (
  IN EFI_HANDLE Image
  )
{
  EFI_STATUS Status;
  if (!SetupRequested ()) return EFI_NOT_READY;
  SanISplashEnd ();
  if (mAgentShellRequested) {
    Print (L"SAN-I AGENT P13001L SHELL\r\n");
    Status = StartFvPayload (Image, &gSanISetupUiFileGuid);
    mAgentShellRequested = FALSE;
    Print (L"SAN-I agent Shell returned %r.\r\n", Status);
    return EFI_ABORTED;
  }
  if (mVolDownSetupRequested) {
    Print (L"P13001L: Volume Down pressed; opening SAN I setup.\r\n");
    mVolDownSetupRequested = FALSE;
  } else {
    Print (L"P13001L: Delete pressed; opening SAN I setup.\r\n");
  }
  Status = StartFvPayload (Image, &gSanISetupUiFileGuid);
  Print (L"P13001L: setup returned %r; returning to firmware boot manager.\r\n", Status);
  return EFI_ABORTED;
}

/* Give an already-waiting PC or physical Volume Down press a bounded 1.5s window
 * after the splash banner. Normal boot remains autonomous when no request arrives. */
STATIC
EFI_STATUS
WaitForAgentOrSetup (IN EFI_HANDLE Image)
{
  UINTN Index;
  for (Index = 0; Index < 75; ++Index) {
    if (OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
    gBS->Stall (20000);
  }
  return EFI_NOT_READY;
}

STATIC
BOOLEAN
IsGptPartition (
  IN EFI_DEVICE_PATH_PROTOCOL  *Path
  )
{
  HARDDRIVE_DEVICE_PATH  *HardDrive;

  if (Path == NULL) {
    return FALSE;
  }
  while (!IsDevicePathEnd (Path)) {
    if (DevicePathType (Path) == MEDIA_DEVICE_PATH &&
        DevicePathSubType (Path) == MEDIA_HARDDRIVE_DP) {
      HardDrive = (HARDDRIVE_DEVICE_PATH *)Path;
      if (HardDrive->PartitionNumber >= 1 &&
          HardDrive->SignatureType == SIGNATURE_TYPE_GUID) {
        return TRUE;
      }
    }
    Path = NextDevicePathNode (Path);
  }
  return FALSE;
}

STATIC
EFI_STATUS
TryLaunchLoaderOnHandles (
  IN EFI_HANDLE    Parent,
  IN EFI_HANDLE   *Handles,
  IN UINTN         Count,
  IN BOOLEAN       RequireGpt,
  IN CONST CHAR16 *LoaderPath
  )
{
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *SimpleFs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *File;
  EFI_DEVICE_PATH_PROTOCOL         *Path;
  EFI_DEVICE_PATH_PROTOCOL         *FilePath;
  EFI_STATUS                        Status;
  EFI_HANDLE                        Child;
  UINTN                             Index;

  for (Index = 0; Index < Count; ++Index) {
    Path = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (
                       Handles[Index],
                       &gEfiDevicePathProtocolGuid,
                       (VOID **)&Path
                       )) ||
        (RequireGpt && !IsGptPartition (Path)) ||
        EFI_ERROR (gBS->HandleProtocol (
                       Handles[Index],
                       &gEfiSimpleFileSystemProtocolGuid,
                       (VOID **)&SimpleFs
                       ))) {
      continue;
    }
    Status = SimpleFs->OpenVolume (SimpleFs, &Root);
    if (EFI_ERROR (Status)) {
      continue;
    }
    Status = Root->Open (
                     Root,
                     &File,
                     (CHAR16 *)LoaderPath,
                     EFI_FILE_MODE_READ,
                     0
                     );
    if (EFI_ERROR (Status)) {
      Root->Close (Root);
      continue;
    }
    File->Close (File);
    Root->Close (Root);
    FilePath = FileDevicePath (Handles[Index], LoaderPath);
    if (FilePath == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }
    Child = NULL;
    Status = gBS->LoadImage (FALSE, Parent, FilePath, NULL, 0, &Child);
    FreePool (FilePath);
    if (EFI_ERROR (Status)) {
      return Status;
    }
    Print (L"P13001L: starting %s.\r\n", LoaderPath);
    SanISplashEnd ();
    Status = gBS->StartImage (Child, NULL, NULL);
    /* A real OS handoff never returns. Returning means BDS must fall
       through to Setup/Shell instead of looping this option. */
    if (!EFI_ERROR (Status)) {
      Status = EFI_ABORTED;
    }
    return Status;
  }
  return EFI_NOT_FOUND;
}

STATIC
EFI_STATUS
StartWindowsBootManager (
  IN EFI_HANDLE  Parent
  )
{
  EFI_HANDLE  *Handles;
  EFI_STATUS   Status;
  UINTN        Count;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &Count,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  /* Generic UEFI ESP discovery: accept ANY GPT partition (any partition number
   * and any GUID) so fresh OS installs boot automatically without hardcoded GUIDs. */
  Status = TryLaunchLoaderOnHandles (Parent, Handles, Count, TRUE, L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi");
  if (Status == EFI_NOT_FOUND) {
    Status = TryLaunchLoaderOnHandles (Parent, Handles, Count, TRUE, L"\\EFI\\Boot\\bootaa64.efi");
  }
  if (Status == EFI_NOT_FOUND) {
    Status = TryLaunchLoaderOnHandles (Parent, Handles, Count, FALSE, L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi");
  }
  if (Status == EFI_NOT_FOUND) {
    Status = TryLaunchLoaderOnHandles (Parent, Handles, Count, FALSE, L"\\EFI\\Boot\\bootaa64.efi");
  }

  FreePool (Handles);
  return Status;
}

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        Image,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_SHELL_PARAMETERS_PROTOCOL *Args;
  BOOLEAN PrepareOnly = FALSE;
  (VOID)SystemTable;

  Status = gBS->HandleProtocol (Image, &gEfiShellParametersProtocolGuid, (VOID **)&Args);
  if (!EFI_ERROR (Status) && (Args->Argc > 1)) {
    if ((Args->Argc != 2) || (StrCmp (Args->Argv[1], L"--prepare-only") != 0)) {
      Print (L"AutoBoot [--prepare-only]\r\n");
      return EFI_INVALID_PARAMETER;
    }
    PrepareOnly = TRUE;
  }

  Print (L"P13001L Windows boot path: read-only UFS bootstrap.\r\n");
  Status = CheckFreshStorage ();
  if (Status == EFI_ALREADY_STARTED) {
    /* Resident UFS BlockIO already active: never reset UFS underneath it!
     * Proceed directly to OS loader handoff from the already-mounted ESP. */
    if (PrepareOnly) {
      Print (L"Storage already prepared.\r\n");
      return EFI_SUCCESS;
    }
    Print (L"P13001L: UFS BlockIO already resident; launching OS loader directly.\r\n");
    goto LaunchOs;
  }
  if (EFI_ERROR (Status)) {
    Print (L"Fresh storage session required (%r). Restart firmware before retrying.\r\n", Status);
    return Status;
  }
  (VOID)SanISplashBegin (0xA1);
  if (!PrepareOnly && WaitForAgentOrSetup (Image) == EFI_ABORTED) return EFI_ABORTED;
  Print (L"[1/6] UFS link wake\r\n");
  Status = StartFvPayload (Image, &mUfsWakeFileGuid);
  if (EFI_ERROR (Status)) goto Fail;
  SanISplashProgress (0xA2);
  if (!PrepareOnly && OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
  Print (L"[2/6] UFS HS power profile\r\n");
  Status = StartFvPayload (Image, &mUfsProfileFileGuid);
  if (EFI_ERROR (Status)) goto Fail;
  SanISplashProgress (0xA3);
  if (!PrepareOnly && OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
  Print (L"[3/6] Read-only capacity and GPT preflight\r\n");
  Status = StartFvPayload (Image, &mUfsReadFileGuid);
  if (EFI_ERROR (Status)) goto Fail;
  SanISplashProgress (0xA4);
  if (!PrepareOnly && OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
  Print (L"[4/6] UFS ACPI publication\r\n");
  Status = StartFvPayload (Image, &mUfsAcpiFileGuid);
  if (EFI_ERROR (Status)) goto Fail;
  SanISplashProgress (0xA5);
  if (!PrepareOnly && OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
  Print (L"[5/6] Read-only UFS BlockIO\r\n");
  Status = StartFvPayload (Image, &mUfsBlockFileGuid);
  if (EFI_ERROR (Status)) goto Fail;
  SanISplashProgress (0xA6);
  if (!PrepareOnly && OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
  Print (L"[6/6] Bounded userdata view\r\n");
  Status = StartFvPayload (Image, &mUserdataViewFileGuid);
  if (EFI_ERROR (Status)) goto Fail;
  if (PrepareOnly) {
    SanISplashEnd ();
    Print (L"Storage preparation complete. No OS loader started.\r\n");
    return EFI_SUCCESS;
  }
  SanISplashProgress (0xA7);
  if (!PrepareOnly && OpenSetupIfRequested (Image) == EFI_ABORTED) return EFI_ABORTED;
LaunchOs:
  {
    GPU_CLOCK_SNAPSHOT OriginalGpuClock;
    BOOLEAN GpuDvfsPrepared = FALSE;
    EFI_STATUS DvfsStatus = P13001LPrepareGpuDvfs (&OriginalGpuClock);
    if (!EFI_ERROR (DvfsStatus)) {
      GpuDvfsPrepared = TRUE;
      Print (L"P13001L: GPU DVFS + LVTS ACPI handoff prepared (390 MHz floor).\r\n");
    } else if (DvfsStatus == EFI_ABORTED) {
      Status = DvfsStatus;
      goto Fail;
    } else {
      Print (L"P13001L: GPU DVFS handoff skipped (%r); continuing baseline boot.\r\n", DvfsStatus);
    }
    Status = StartWindowsBootManager (Image);
    if (GpuDvfsPrepared) {
      (VOID)P13001LRestoreGpuDvfs (&OriginalGpuClock);
    }
  }

Fail:
  SanISplashEnd ();
  Print (L"P13001L Windows boot path returned %r; returning to firmware boot manager.\r\n", Status);
  return Status;
}
