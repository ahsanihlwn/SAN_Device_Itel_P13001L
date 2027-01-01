/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline candidate board-specific ReadyToBoot ACPI provider for MT6789
 * Battery & Charger (ACPI\SANI0005: PWRAP 0x10026000 + I2C5 0x11017000).
 * Does not access any MMIO registers or modify storage.
 * Shares marker GUID with BATACPI.EFI so both remain mutually idempotent.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "PlatformTablesDiag.h"
#include "BootloaderConfig.h"
#include "Mtk6366BatteryAml.h"

extern EFI_GUID gMt6789BootInfoHobGuid;

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK6366_BAT_ACPI_MARKER;

#define MARKER_SIGNATURE SIGNATURE_64('P', '1', '3', 'B', 'A', 'T', '0', '1')

STATIC EFI_GUID mMarkerGuid = {
  0x9b4d3e71, 0x6c2f, 0x4a19, { 0xb8, 0x52, 0x3d, 0x41, 0xe7, 0x90, 0x2c, 0x04 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC BOOLEAN RegStartsWith(CONST VOID *Fdt, INT32 Node, UINT32 Base, UINT32 MinSize) {
  INT32 Len;
  CONST fdt32_t *Prop = fdt_getprop(Fdt, Node, "reg", &Len);
  return Prop != NULL &&
         Len >= 16 &&
         fdt32_to_cpu(Prop[0]) == 0 &&
         fdt32_to_cpu(Prop[1]) == Base &&
         fdt32_to_cpu(Prop[2]) == 0 &&
         fdt32_to_cpu(Prop[3]) >= MinSize;
}

STATIC BOOLEAN NodeEnabled(CONST VOID *Fdt, INT32 Node) {
  INT32 Len;
  CONST CHAR8 *Status = fdt_getprop(Fdt, Node, "status", &Len);
  return Status == NULL ||
         fdt_stringlist_contains(Status, Len, "okay") ||
         fdt_stringlist_contains(Status, Len, "ok");
}

STATIC EFI_STATUS BoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  CONST fdt32_t *Prop;
  MT6789_BOOTLOADER_CONFIG Config;
  INT32 Pwrap, Pmic, I2c5, Charger, Len;

  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) {
    return EFI_NOT_FOUND;
  }

  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) {
    return EFI_COMPROMISED_DATA;
  }

  Fdt = (CONST VOID *)(UINTN)Info->FdtAddress;
  if (EFI_ERROR(ReadBootloaderConfig(Fdt, Info->FdtSize, &Config)) ||
      fdt_node_check_compatible(Fdt, 0, "mediatek,MT6789") != 0) {
    return EFI_UNSUPPORTED;
  }

  Pwrap = fdt_path_offset(Fdt, "/soc/pwrap@10026000");
  if (Pwrap < 0 ||
      fdt_node_check_compatible(Fdt, Pwrap, "mediatek,mt6789-pwrap") != 0 ||
      !NodeEnabled(Fdt, Pwrap) ||
      !RegStartsWith(Fdt, Pwrap, 0x10026000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  Pmic = fdt_subnode_offset(Fdt, Pwrap, "mt6366");
  if (Pmic < 0 ||
      fdt_node_check_compatible(Fdt, Pmic, "mediatek,mt6366") != 0 ||
      !NodeEnabled(Fdt, Pmic)) {
    return EFI_UNSUPPORTED;
  }

  I2c5 = fdt_path_offset(Fdt, "/soc/i2c@11017000");
  if (I2c5 < 0 ||
      fdt_node_check_compatible(Fdt, I2c5, "mediatek,mt6983-i2c") != 0 ||
      !NodeEnabled(Fdt, I2c5) ||
      !RegStartsWith(Fdt, I2c5, 0x11017000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  Charger = fdt_subnode_offset(Fdt, I2c5, "sc8989x@6A");
  if (Charger < 0) {
    Charger = fdt_subnode_offset(Fdt, I2c5, "sc8989x@6a");
  }
  if (Charger < 0 ||
      fdt_node_check_compatible(Fdt, Charger, "sc,sc8989x_charger") != 0 ||
      !NodeEnabled(Fdt, Charger)) {
    return EFI_UNSUPPORTED;
  }

  Prop = fdt_getprop(Fdt, Charger, "reg", &Len);
  if (!Prop || Len != 4 || fdt32_to_cpu(Prop[0]) != 0x6AU) {
    return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}

STATIC VOID EFIAPI InstallBatteryTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK6366_BAT_ACPI_MARKER *Marker;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);

  Status = BoardCheck();
  if (EFI_ERROR(Status)) {
    goto Done;
  }

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    Status = EFI_UNSUPPORTED;
    goto Done;
  }

  Status = EfiGetSystemConfigurationTable(&mMarkerGuid, &Existing);
  if (!EFI_ERROR(Status)) {
    Status = EFI_ALREADY_STARTED;
    goto Done;
  }

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) {
    goto Done;
  }

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Done;
  }

  Marker->Signature = MARKER_SIGNATURE;
  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mBatteryAml, sizeof(mBatteryAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) {
    FreePool(Marker);
    goto Done;
  }

  Status = gBS->InstallConfigurationTable(&mMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    EFI_STATUS Undo = Acpi->UninstallAcpiTable(Acpi, Marker->TableKey);
    if (!EFI_ERROR(Undo)) {
      FreePool(Marker);
    }
  }

Done:
  DEBUG((DEBUG_INFO, "MT6789 battery ACPI ReadyToBoot: %r\n", Status));
}

EFI_STATUS EFIAPI BatteryAcpiDxeEntry(EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table) {
  EFI_EVENT Event;
  (VOID)Image;
  (VOID)Table;
  return EfiCreateEventReadyToBootEx(TPL_CALLBACK, InstallBatteryTable, NULL, &Event);
}
