/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "../../../AcpiDxe/MT6366_AW87391_Audio/AudioAcpiDxe/AudioAml.h"
#include "../../../vendor/MT6789_ACPI/ARM_Mali-G57_MC2/MaliDisplayAcpiDxe/MaliDisplayColdAml.h"
#include "GpuDvfsAml.h"
#include "CpuFreqAml.h"
#include "GpuDvfsHandoff.h"

typedef struct {
  CONST UINT8 *Prior;
  UINTN       PriorBytes;
  CONST UINT8 *Next;
  UINTN       NextBytes;
} GPU_HANDOFF_TABLE;

/* Stock bl2_ext devinfo[0x6D] ("golden_temp") maps to physical EFUSE 0x11C101A4
 * (bits 31:24 = 0x3C = 60 on P13001L); 0x11C101B4 is TS2_2/3 count_r. */
#define LVTS_GOLDEN_TEMP_FUSE 0x11C101A4U

STATIC UINT8 mPatchedGpuLvtsAml[sizeof (mGpuLvtsAml)];

/* Install split audio before exposing the Mali divider, and undo in reverse. */
STATIC CONST GPU_HANDOFF_TABLE mTables[] = {
  { mAudioAml, sizeof (mAudioAml), mAudioSplitAml, sizeof (mAudioSplitAml) },
  { mMt6789MaliDisplayColdAml, sizeof (mMt6789MaliDisplayColdAml), mGpuDvfsAml, sizeof (mGpuDvfsAml) },
  { NULL, 0, mPatchedGpuLvtsAml, sizeof (mPatchedGpuLvtsAml) },
  { NULL, 0, mP13001LCpuFreqAml, sizeof (mP13001LCpuFreqAml) }
};

STATIC BOOLEAN
BuildPatchedGpuLvtsTable (VOID)
{
  STATIC CONST UINT8 Marker[] = { 'G', 'R', 'E', 'F', 0x0C, 0x89, 0x67, 0x23, 0xD5 };
  CONST UINT32 Golden = MmioRead32 (LVTS_GOLDEN_TEMP_FUSE) >> 24;
  UINTN PatchOffset = 0;
  UINT8 Checksum = 0;

  if (Golden == 0 || Golden >= 0xFF) {
    return FALSE;
  }
  CopyMem (mPatchedGpuLvtsAml, mGpuLvtsAml, sizeof (mGpuLvtsAml));
  for (UINTN Index = sizeof (EFI_ACPI_SDT_HEADER);
       Index + sizeof (Marker) <= sizeof (mPatchedGpuLvtsAml); ++Index) {
    if (CompareMem (mPatchedGpuLvtsAml + Index, Marker, sizeof (Marker)) == 0) {
      if (PatchOffset != 0) {
        return FALSE;
      }
      PatchOffset = Index + sizeof (Marker) - sizeof (Golden);
    }
  }
  if (PatchOffset == 0) {
    return FALSE;
  }
  for (UINTN Byte = 0; Byte < sizeof (Golden); ++Byte) {
    mPatchedGpuLvtsAml[PatchOffset + Byte] = (UINT8)(Golden >> (8U * Byte));
  }
  mPatchedGpuLvtsAml[OFFSET_OF (EFI_ACPI_SDT_HEADER, Checksum)] = 0;
  for (UINTN Index = 0; Index < sizeof (mPatchedGpuLvtsAml); ++Index) {
    Checksum = (UINT8)(Checksum - mPatchedGpuLvtsAml[Index]);
  }
  mPatchedGpuLvtsAml[OFFSET_OF (EFI_ACPI_SDT_HEADER, Checksum)] = Checksum;
  return TRUE;
}

typedef struct {
  UINTN Prior;
  UINTN Next;
} GPU_HANDOFF_KEYS;

/* Shared marker layout with the production and diagnostic audio publishers. */
typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} GPU_HANDOFF_AUDIO_MARKER;

STATIC EFI_GUID mBoardGuid = P13001L_PLATFORM_TABLES_GUID;
STATIC EFI_GUID mAudioMarkerGuid = {
  0x9e5c2b14, 0x3a87, 0x4d62, { 0xa4, 0x19, 0x71, 0x50, 0xbc, 0x8e, 0x2f, 0x08 }
};

STATIC EFI_STATUS
FindTables (IN EFI_ACPI_SDT_PROTOCOL *Sdt, OUT GPU_HANDOFF_KEYS *Keys)
{
  ZeroMem (Keys, sizeof (*Keys) * ARRAY_SIZE (mTables));
  for (UINTN Index = 0; Index < 512; ++Index) {
    EFI_ACPI_SDT_HEADER *Table;
    EFI_ACPI_TABLE_VERSION Version;
    UINTN Key;
    EFI_STATUS Status = Sdt->GetAcpiTable (Index, &Table, &Version, &Key);
    if (Status == EFI_NOT_FOUND) {
      return EFI_SUCCESS;
    }
    if (EFI_ERROR (Status) || Table == NULL) {
      return EFI_COMPROMISED_DATA;
    }
    if (Table->Signature != SIGNATURE_32 ('S', 'S', 'D', 'T')) {
      continue;
    }
    for (UINTN Slot = 0; Slot < ARRAY_SIZE (mTables); ++Slot) {
      CONST GPU_HANDOFF_TABLE *Image = &mTables[Slot];
      CONST UINTN OemOffset = OFFSET_OF (EFI_ACPI_SDT_HEADER, OemTableId);
      CONST UINTN IdSize = sizeof (Table->OemTableId);
      if (CompareMem (Table->OemTableId, Image->Next + OemOffset, IdSize) != 0 &&
          (Image->Prior == NULL || CompareMem (Table->OemTableId, Image->Prior + OemOffset, IdSize) != 0)) {
        continue;
      }
      if (Key != 0 && Keys[Slot].Prior == 0 && Table->Length == Image->PriorBytes &&
          CompareMem (Table, Image->Prior, Image->PriorBytes) == 0) {
        Keys[Slot].Prior = Key;
      } else if (Key != 0 && Keys[Slot].Next == 0 && Table->Length == Image->NextBytes &&
                 CompareMem (Table, Image->Next, Image->NextBytes) == 0) {
        Keys[Slot].Next = Key;
      } else {
        return EFI_COMPROMISED_DATA;
      }
    }
  }
  return EFI_COMPROMISED_DATA;
}

STATIC EFI_STATUS
RestoreTables (
  IN EFI_ACPI_SDT_PROTOCOL *Sdt, IN EFI_ACPI_TABLE_PROTOCOL *Acpi,
  IN OUT GPU_HANDOFF_AUDIO_MARKER *Audio
  )
{
  GPU_HANDOFF_KEYS Keys[ARRAY_SIZE (mTables)];
  EFI_STATUS Status = FindTables (Sdt, Keys);
  if (EFI_ERROR (Status)) {
    return EFI_ABORTED;
  }
  for (UINTN Index = ARRAY_SIZE (mTables); Index > 0; --Index) {
    CONST UINTN Slot = Index - 1;
    UINTN Key;
    if (Keys[Slot].Next && EFI_ERROR (Acpi->UninstallAcpiTable (Acpi, Keys[Slot].Next))) {
      return EFI_ABORTED;
    }
    if (!Keys[Slot].Prior && mTables[Slot].Prior && EFI_ERROR (Acpi->InstallAcpiTable (
          Acpi, (VOID *)mTables[Slot].Prior, mTables[Slot].PriorBytes, &Key))) {
      return EFI_ABORTED;
    }
  }
  Status = FindTables (Sdt, Keys);
  if (EFI_ERROR (Status)) {
    return EFI_ABORTED;
  }
  for (UINTN Slot = 0; Slot < ARRAY_SIZE (mTables); ++Slot) {
    if (Keys[Slot].Next || (Keys[Slot].Prior == 0) != (mTables[Slot].Prior == NULL)) {
      return EFI_ABORTED;
    }
  }
  Audio->TableKey = Keys[0].Prior;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
PrepareTables (
  IN EFI_ACPI_SDT_PROTOCOL *Sdt, IN EFI_ACPI_TABLE_PROTOCOL *Acpi,
  IN OUT GPU_HANDOFF_AUDIO_MARKER *Audio
  )
{
  GPU_HANDOFF_KEYS Keys[ARRAY_SIZE (mTables)];
  EFI_STATUS Status = FindTables (Sdt, Keys);
  if (EFI_ERROR (Status) || Keys[0].Prior != Audio->TableKey) {
    return EFI_NOT_READY;
  }
  for (UINTN Slot = 0; Slot < ARRAY_SIZE (mTables); ++Slot) {
    if (Keys[Slot].Next || (Keys[Slot].Prior == 0) != (mTables[Slot].Prior == NULL)) {
      return EFI_NOT_READY;
    }
  }
  for (UINTN Slot = 0; Slot < ARRAY_SIZE (mTables); ++Slot) {
    UINTN NewKey;
    if ((Keys[Slot].Prior && EFI_ERROR (Acpi->UninstallAcpiTable (Acpi, Keys[Slot].Prior))) ||
        EFI_ERROR (Acpi->InstallAcpiTable (Acpi, (VOID *)mTables[Slot].Next, mTables[Slot].NextBytes, &NewKey))) {
      return EFI_ERROR (RestoreTables (Sdt, Acpi, Audio)) ? EFI_ABORTED : EFI_DEVICE_ERROR;
    }
  }
  Status = FindTables (Sdt, Keys);
  if (!EFI_ERROR (Status)) {
    for (UINTN Slot = 0; Slot < ARRAY_SIZE (mTables); ++Slot) {
      if (Keys[Slot].Prior || !Keys[Slot].Next) {
        Status = EFI_DEVICE_ERROR;
      }
    }
  }
  if (EFI_ERROR (Status)) {
    return EFI_ERROR (RestoreTables (Sdt, Acpi, Audio)) ? EFI_ABORTED : EFI_DEVICE_ERROR;
  }
  Audio->TableKey = Keys[0].Next;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
LocateHandoff (
  OUT EFI_ACPI_SDT_PROTOCOL **Sdt, OUT EFI_ACPI_TABLE_PROTOCOL **Acpi,
  OUT GPU_HANDOFF_AUDIO_MARKER **Audio
  )
{
  P13001L_PLATFORM_TABLES_DIAG *Diag;
  if (EFI_ERROR (EfiGetSystemConfigurationTable (&mBoardGuid, (VOID **)&Diag)) ||
      !Diag || Diag->Size != sizeof (*Diag) || Diag->Version != 1 || Diag->AcpiCount != 4 ||
      EFI_ERROR (Diag->Contract) || EFI_ERROR (Diag->Acpi) ||
      EFI_ERROR (EfiGetSystemConfigurationTable (&mAudioMarkerGuid, (VOID **)Audio)) ||
      !*Audio || (*Audio)->Signature != 0x3830445541333150ULL || !(*Audio)->TableKey ||
      EFI_ERROR (gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)Sdt)) ||
      EFI_ERROR (gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)Acpi))) {
    return EFI_NOT_READY;
  }
  return EFI_SUCCESS;
}

/* Same stock PWRAP SWINF2 read sequence as the GPUCLK rail probe. */
#define PWRAP_CMD     0x10026880U
#define PWRAP_RDATA   0x10026894U
#define PWRAP_VLDCLR  0x100268A4U
#define PWRAP_STATUS  0x100268A8U

STATIC BOOLEAN
WaitPwrap (IN UINT32 State)
{
  for (UINTN Poll = 0; Poll < 1000; ++Poll) {
    CONST UINT32 Status = MmioRead32 (PWRAP_STATUS);
    if (Status == MAX_UINT32) {
      return FALSE;
    }
    if (((Status >> 1) & 7U) == State) {
      return TRUE;
    }
    gBS->Stall (10);
  }
  return FALSE;
}

STATIC BOOLEAN
ReadRail (VOID *Context, UINT16 Address, UINT16 *Value)
{
  (VOID)Context;
  if (!WaitPwrap (0)) {
    return FALSE;
  }
  MmioWrite32 (PWRAP_CMD, Address);
  if (!WaitPwrap (6)) {
    return FALSE;
  }
  CONST UINT32 Data = MmioRead32 (PWRAP_RDATA);
  MmioWrite32 (PWRAP_VLDCLR, 1);
  *Value = (UINT16)Data;
  return WaitPwrap (0) && Data != MAX_UINT32;
}

STATIC UINT32 ReadClock (VOID *Context, UINTN Address) { (VOID)Context; return MmioRead32 (Address); }
STATIC VOID WriteClock (VOID *Context, UINTN Address, UINT32 Value) { (VOID)Context; MmioWrite32 (Address, Value); }
STATIC VOID Stall (VOID *Context, UINTN Microseconds) { (VOID)Context; gBS->Stall (Microseconds); }
STATIC CONST GPU_CLOCK_IO mClockIo = { NULL, ReadClock, WriteClock, Stall };

EFI_STATUS
P13001LPrepareGpuDvfs (OUT GPU_CLOCK_SNAPSHOT *OriginalClock)
{
  EFI_ACPI_SDT_PROTOCOL *Sdt;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  GPU_HANDOFF_AUDIO_MARKER *Audio;
  EFI_STATUS Status = LocateHandoff (&Sdt, &Acpi, &Audio);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (!BuildPatchedGpuLvtsTable ()) {
    return EFI_NOT_READY;
  }
  Status = PrepareTables (Sdt, Acpi, Audio);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  CONST GPU_RAIL_IO Pmic = { NULL, ReadRail, NULL };
  CONST GPU_CLOCK_TRIAL_RESULT Clock = GpuClockPrepareBootFloor (&mClockIo, &Pmic, OriginalClock);
  if (Clock == GpuTrialApplied) {
    return EFI_SUCCESS;
  }
  Status = RestoreTables (Sdt, Acpi, Audio);
  return EFI_ERROR (Status) || Clock == GpuTrialRestoreUnverified ? EFI_ABORTED : EFI_NOT_READY;
}

EFI_STATUS
P13001LRestoreGpuDvfs (IN CONST GPU_CLOCK_SNAPSHOT *OriginalClock)
{
  EFI_ACPI_SDT_PROTOCOL *Sdt;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  GPU_HANDOFF_AUDIO_MARKER *Audio;
  if (EFI_ERROR (LocateHandoff (&Sdt, &Acpi, &Audio))) {
    return EFI_ABORTED;
  }
  CONST GPU_CLOCK_TRIAL_RESULT Clock = GpuClockRestoreBootFloor (&mClockIo, OriginalClock);
  CONST EFI_STATUS Status = RestoreTables (Sdt, Acpi, Audio);
  return EFI_ERROR (Status) || Clock != GpuTrialRestored ? EFI_ABORTED : EFI_SUCCESS;
}
