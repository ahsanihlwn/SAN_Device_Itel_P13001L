/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Admit only the compiled P13001L controller, PHY and clock-provider contract.
 * Phandle numbers are resolved, not hardcoded. This function never touches MMIO.
 */
#include "UsbBoard.h"
#include <libfdt.h>

STATIC BOOLEAN Word(CONST VOID *F, INT32 N, CONST CHAR8 *Name, UINT32 Expected) {
  INT32 Length;
  CONST fdt32_t *P=fdt_getprop(F,N,Name,&Length);
  return P!=NULL && Length==4 && fdt32_to_cpu(P[0])==Expected;
}
STATIC BOOLEAN Enabled(CONST VOID *F, INT32 N) {
  INT32 L;
  CONST CHAR8 *P=fdt_getprop(F,N,"status",&L);
  return P==NULL || fdt_stringlist_contains(P,L,"okay") || fdt_stringlist_contains(P,L,"ok");
}
STATIC BOOLEAN Registers(CONST VOID *F, INT32 N, UINT32 Base, UINT32 Size, UINTN Count) {
  INT32 Length, Parent=fdt_parent_offset(F,N);
  CONST fdt32_t *P;
  if (Parent<0 || !Word(F,Parent,"#address-cells",2) || !Word(F,Parent,"#size-cells",2)) return FALSE;
  P=fdt_getprop(F,N,"reg",&Length);
  return P!=NULL && Length==(INT32)(Count*16) && fdt32_to_cpu(P[0])==0 &&
    fdt32_to_cpu(P[1])==Base && fdt32_to_cpu(P[2])==0 && fdt32_to_cpu(P[3])==Size;
}
STATIC BOOLEAN Clock(CONST VOID *F, UINT32 Handle, UINT32 Id, CONST CHAR8 *Compat, UINT32 Base) {
  INT32 Node=fdt_node_offset_by_phandle(F,Handle);
  (VOID)Id;
  return Node>=0 && Enabled(F,Node) && !fdt_node_check_compatible(F,Node,Compat) &&
    Word(F,Node,"#clock-cells",1) && Registers(F,Node,Base,0x1000,1);
}
EFI_STATUS UsbReadBoard(CONST VOID *F, UINT32 Size, USB_BOARD *B) {
  INT32 Node, Phy, Parent, Length, Fixed;
  CONST fdt32_t *P;
  if (F==NULL || B==NULL || Size<40 || Size>0x400000) return EFI_INVALID_PARAMETER;
  if (fdt_check_header(F) || fdt_totalsize(F)>Size || fdt_totalsize(F)<40) return EFI_COMPROMISED_DATA;
  Node=fdt_node_offset_by_compatible(F,-1,"mediatek,mt6789-usb20");
  if (Node<0) return EFI_NOT_FOUND;
  if (!Enabled(F,Node) || !Registers(F,Node,0x11200000,0x10000,2) || !Word(F,Node,"num_eps",16)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Node,"reg",&Length);
  if (fdt32_to_cpu(P[4]) || fdt32_to_cpu(P[5])!=0x11f40000 || fdt32_to_cpu(P[6]) || fdt32_to_cpu(P[7])!=0x10000) return EFI_UNSUPPORTED;
  if (fdt_stringlist_search(F,Node,"clock-names","sys_clk")!=0 ||
      fdt_stringlist_search(F,Node,"clock-names","ref_clk")!=1 ||
      fdt_stringlist_search(F,Node,"clock-names","src_clk")!=2) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Node,"clocks",&Length);
  if (P==NULL || Length!=24 || fdt32_to_cpu(P[1])!=34 || fdt32_to_cpu(P[3])!=29 || fdt32_to_cpu(P[5])!=13 ||
      !Clock(F,fdt32_to_cpu(P[0]),34,"mediatek,mt6789-infracfg_ao",0x10001000) ||
      !Clock(F,fdt32_to_cpu(P[2]),29,"mediatek,mt6789-topckgen",0x10000000) ||
      !Clock(F,fdt32_to_cpu(P[4]),13,"mediatek,mt6789-apmixedsys",0x1000c000)) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Node,"phys",&Length);
  if (P==NULL || Length!=8 || fdt32_to_cpu(P[1])!=3) return EFI_UNSUPPORTED;
  Phy=fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[0]));
  if (Phy<0 || !Enabled(F,Phy) || !Registers(F,Phy,0x11f40000,0x700,1) || !Word(F,Phy,"#phy-cells",1)) return EFI_UNSUPPORTED;
  Parent=fdt_parent_offset(F,Phy);
  if (Parent<0 || !Enabled(F,Parent) || fdt_node_check_compatible(F,Parent,"mediatek,generic-tphy-v2")) return EFI_UNSUPPORTED;
  P=fdt_getprop(F,Phy,"clocks",&Length);
  if (P==NULL || Length!=4) return EFI_UNSUPPORTED;
  Fixed=fdt_node_offset_by_phandle(F,fdt32_to_cpu(P[0]));
  if (Fixed<0 || fdt_node_check_compatible(F,Fixed,"fixed-clock") || !Word(F,Fixed,"clock-frequency",26000000)) return EFI_UNSUPPORTED;
  B->Controller=0x11200000; B->Phy=0x11f40300;
  B->Infra=0x10001000; B->Top=0x10000000; B->Apmixed=0x1000c000;
  return EFI_SUCCESS;
}
