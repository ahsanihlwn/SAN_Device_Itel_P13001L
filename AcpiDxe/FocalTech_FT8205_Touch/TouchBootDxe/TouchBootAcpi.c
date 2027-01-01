/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Experimental board-specific, ReadyToBoot touch ACPI provider. Offline only.
 * Does not access SPI registers or initialize the touch controller. */
#include <PiDxe.h>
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
#include "../../Applications/Fastboot/BootloaderConfig.h"
#include "../../Applications/TouchAcpiCandidate/P130TouchAml.h"
extern EFI_GUID gP13001LBootInfoHobGuid;
typedef struct { UINT64 Signature; UINTN TableKey; } TOUCH_ACPI_MARKER;
#define MARKER_SIGNATURE SIGNATURE_64('P','1','3','T','O','U','C','1')
STATIC EFI_GUID mMarkerGuid={0x8d3a13ea,0x1301,0x4a29,{0x9a,0x11,0x70,0x13,0x02,0x30,0x42,0x67}};
STATIC EFI_GUID mDiagGuid=P13001L_PLATFORM_TABLES_GUID;
STATIC BOOLEAN Reg(CONST VOID *F, INT32 Node, UINT32 Base) {
  INT32 Len; CONST fdt32_t *P = fdt_getprop(F, Node, "reg", &Len);
  return P && Len >= 16 && !fdt32_to_cpu(P[0]) && fdt32_to_cpu(P[1]) == Base &&
         !fdt32_to_cpu(P[2]) && fdt32_to_cpu(P[3]) >= 0x1000;
}
STATIC BOOLEAN Enabled(CONST VOID *F, INT32 Node) {
  INT32 Len; CONST CHAR8 *P=fdt_getprop(F,Node,"status",&Len);
  return !P || fdt_stringlist_contains(P,Len,"okay") || fdt_stringlist_contains(P,Len,"ok");
}
STATIC EFI_STATUS BoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gP13001LBootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info; CONST VOID *F; CONST fdt32_t *P;
  P13001L_BOOTLOADER_CONFIG Config; INT32 Spi, Touch, Infra, Top, Pll, Gpio, Len;
  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  F = (CONST VOID *)(UINTN)Info->FdtAddress;
  if (EFI_ERROR(ReadBootloaderConfig(F, Info->FdtSize, &Config)) ||
      fdt_node_check_compatible(F, 0, "mediatek,MT6789")) return EFI_UNSUPPORTED;
  Spi = fdt_path_offset(F, "/soc/spi0@1100a000");
  if (Spi < 0 || fdt_node_check_compatible(F,Spi,"mediatek,mt6789-spi") || !Enabled(F,Spi)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Spi,"reg",&Len);
  if (!P || Len != 16 || fdt32_to_cpu(P[0]) != 0 || fdt32_to_cpu(P[1]) != 0x1100a000U ||
      fdt32_to_cpu(P[2]) != 0 || fdt32_to_cpu(P[3]) < 0x100U) return EFI_UNSUPPORTED;
  Touch = fdt_subnode_offset(F,Spi,"focaltech@0");
  if (Touch < 0 || fdt_node_check_compatible(F,Touch,"focaltech,fts") || !Enabled(F,Touch)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Touch,"reg",&Len);
  if (!P || Len!=4 || fdt32_to_cpu(P[0])!=0) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Touch,"spi-max-frequency",&Len);
  if (!P || Len!=4 || fdt32_to_cpu(P[0])!=6000000U) return EFI_UNSUPPORTED;
  if (fdt_stringlist_search(F,Spi,"clock-names","parent-clk") != 0 ||
      fdt_stringlist_search(F,Spi,"clock-names","sel-clk") != 1 ||
      fdt_stringlist_search(F,Spi,"clock-names","spi-clk") != 2) return EFI_UNSUPPORTED;
  P = fdt_getprop(F,Spi,"clocks",&Len);
  if (!P || Len != 24 || fdt32_to_cpu(P[1]) != 127 || fdt32_to_cpu(P[3]) != 18 ||
      fdt32_to_cpu(P[5]) != 19 || fdt32_to_cpu(P[0]) != fdt32_to_cpu(P[2])) return EFI_UNSUPPORTED;
  Top = fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[0]));
  Infra = fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[4]));
  if (Infra < 0 || Top < 0 || fdt_node_check_compatible(F,Infra,"mediatek,mt6789-infracfg_ao") ||
      fdt_node_check_compatible(F,Top,"mediatek,mt6789-topckgen") ||
      !Reg(F,Infra,0x10001000U) || !Reg(F,Top,0x10000000U)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Top,"#clock-cells",&Len);
  if (!P || Len != 4 || fdt32_to_cpu(P[0]) != 1) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Infra,"#clock-cells",&Len);
  if (!P || Len != 4 || fdt32_to_cpu(P[0]) != 1) return EFI_UNSUPPORTED;
  Pll=fdt_path_offset(F,"/syscon@1000C000");
  if (Pll < 0 || fdt_node_check_compatible(F,Pll,"mediatek,mt6789-apmixedsys") ||
      !Reg(F,Pll,0x1000c000U)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Touch,"focaltech,reset-gpio",&Len);
  if (!P || Len!=12 || fdt32_to_cpu(P[1])!=152 || fdt32_to_cpu(P[2])!=0) return EFI_UNSUPPORTED;
  Gpio=fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[0]));
  if (Gpio<0 || fdt_node_check_compatible(F,Gpio,"mediatek,mt6789-pinctrl") ||
      !Reg(F,Gpio,0x10005000U) || !fdt_getprop(F,Gpio,"gpio-controller",NULL)) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}


extern EFI_STATUS TouchInitialize(VOID);
extern EFI_STATUS TouchInstallAbsolutePointer(VOID);
STATIC VOID EFIAPI InstallTouchTable(EFI_EVENT Event,VOID *Context) {
 EFI_STATUS Status; EFI_ACPI_TABLE_PROTOCOL *Acpi; P13001L_PLATFORM_TABLES_DIAG *Diag;
 TOUCH_ACPI_MARKER *Marker;VOID *Existing; (VOID)Context;gBS->CloseEvent(Event);
 Status=BoardCheck();if(EFI_ERROR(Status))goto Done;
 Status=EfiGetSystemConfigurationTable(&mDiagGuid,(VOID **)&Diag);
 if(EFI_ERROR(Status)||!Diag||Diag->Version!=1||Diag->Size!=sizeof(*Diag)||
    EFI_ERROR(Diag->Contract)||EFI_ERROR(Diag->Acpi)||Diag->AcpiCount!=4){Status=EFI_UNSUPPORTED;goto Done;}
 Status=EfiGetSystemConfigurationTable(&mMarkerGuid,&Existing);
 if(!EFI_ERROR(Status)){Status=EFI_ALREADY_STARTED;goto Done;}
 Status=TouchInitialize();if(EFI_ERROR(Status))goto Done;
 (VOID)TouchInstallAbsolutePointer();
 Status=gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid,NULL,(VOID **)&Acpi);if(EFI_ERROR(Status))goto Done;
 Marker=AllocateZeroPool(sizeof(*Marker));if(!Marker){Status=EFI_OUT_OF_RESOURCES;goto Done;}
 Marker->Signature=MARKER_SIGNATURE;
 Status=Acpi->InstallAcpiTable(Acpi,(VOID *)mTouchAml,sizeof(mTouchAml),&Marker->TableKey);
 if(EFI_ERROR(Status)){FreePool(Marker);goto Done;}
 Status=gBS->InstallConfigurationTable(&mMarkerGuid,Marker);
 if(EFI_ERROR(Status)){
  EFI_STATUS Undo=Acpi->UninstallAcpiTable(Acpi,Marker->TableKey);
  if(!EFI_ERROR(Undo))FreePool(Marker);
 }
Done:
 DEBUG((DEBUG_INFO,"P13001L touch ACPI ReadyToBoot: %r\n",Status));
}
EFI_STATUS EFIAPI TouchAcpiDxeEntry(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table){
 EFI_EVENT Event;(VOID)Image;(VOID)Table;
 return EfiCreateEventReadyToBootEx(TPL_CALLBACK,InstallTouchTable,NULL,&Event);
}
