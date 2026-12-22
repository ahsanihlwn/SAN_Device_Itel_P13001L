/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Separate translation unit for MT6789 BootInfo HOB + live LK FDT board
 * contract validation so EmbeddedPkg <libfdt_env.h> never collides with
 * toolchain <stdint.h> included by freestanding AudioCore headers.
 */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/HobLib.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "../../Applications/Fastboot/BootloaderConfig.h"

extern EFI_GUID gMt6789BootInfoHobGuid;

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

EFI_STATUS MtkAw87391AudioDxeBoardCheck(VOID) {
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
