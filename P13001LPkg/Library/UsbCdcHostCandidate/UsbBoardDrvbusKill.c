/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <libfdt.h>
#include "UsbBoard.h"
#include "UsbBoardDrvbusKill.h"
#define GPIO86_BIT (1U<<22)
EFI_STATUS P13BoardDrvbusKillOpen(P13_BOARD_DRVBUS_KILL*S,CONST VOID*Fdt,UINT32 FdtSize,
 VOID*Context,int (*PinLease)(VOID *)){
 USB_BOARD Board;EFI_STATUS Status;INT32 I2c,Charger,Gpio,Length;CONST fdt32_t *P;
 if(!S||!Fdt||!FdtSize||!PinLease||S->Open||S->Fault)return EFI_INVALID_PARAMETER;
 Status=UsbReadBoard(Fdt,FdtSize,&Board);if(EFI_ERROR(Status))return Status;
 I2c=fdt_path_offset(Fdt,"/soc/i2c@11017000");
 if(I2c<0||fdt_node_check_compatible(Fdt,I2c,"mediatek,mt6983-i2c"))return EFI_UNSUPPORTED;
 Charger=fdt_subnode_offset(Fdt,I2c,"sc8989x@6A");
 if(Charger<0||fdt_node_check_compatible(Fdt,Charger,"sc,sc8989x_charger"))return EFI_UNSUPPORTED;
 P=fdt_getprop(Fdt,Charger,"reg",&Length);if(!P||Length!=4||fdt32_to_cpu(P[0])!=0x6a)return EFI_UNSUPPORTED;
 P=fdt_getprop(Fdt,Charger,"sc,drvbus-gpio",&Length);if(!P||Length!=12||fdt32_to_cpu(P[1])!=86)return EFI_UNSUPPORTED;
 Gpio=fdt_node_offset_by_phandle(Fdt,fdt32_to_cpu(P[0]));
 if(Gpio<0||fdt_node_check_compatible(Fdt,Gpio,"mediatek,mt6789-pinctrl"))return EFI_UNSUPPORTED;
 P=fdt_getprop(Fdt,Gpio,"reg",&Length);
 if(!P||Length<16||fdt32_to_cpu(P[0])||fdt32_to_cpu(P[1])!=0x10005000U||fdt32_to_cpu(P[2])||fdt32_to_cpu(P[3])<0x414U)return EFI_UNSUPPORTED;
 S->Context=Context;S->PinLeaseValid=PinLease;S->GpioBase=0x10005000U;
 if(PinLease(Context)!=1){S->Fault=TRUE;return EFI_NOT_READY;}
 S->Open=TRUE;return EFI_SUCCESS;
}
VOID P13BoardDrvbusEmergencyOff(VOID*Context){
 P13_BOARD_DRVBUS_KILL*S=Context;UINT32 Mode,Dir,Out,In;
 if(S)S->PinLow=FALSE;
 if(!S||!S->Open||!S->PinLeaseValid||S->PinLeaseValid(S->Context)!=1){if(S)S->Fault=TRUE;return;}
 S->Attempted=TRUE;Mode=MmioRead32(S->GpioBase+0x3a0U);Dir=MmioRead32(S->GpioBase+0x20U);
 if(((Mode>>24)&15U)!=0||!(Dir&GPIO86_BIT)||S->PinLeaseValid(S->Context)!=1){S->Fault=TRUE;return;}
 /* Atomic CLEAR alias derived from shipped pinctrl driver, not a mode change. */
 MmioWrite32(S->GpioBase+0x128U,GPIO86_BIT);MemoryFence();
 Out=MmioRead32(S->GpioBase+0x120U);In=MmioRead32(S->GpioBase+0x220U);
 Mode=MmioRead32(S->GpioBase+0x3a0U);Dir=MmioRead32(S->GpioBase+0x20U);
 if(S->PinLeaseValid(S->Context)!=1||((Mode>>24)&15U)!=0||!(Dir&GPIO86_BIT)||((Out|In)&GPIO86_BIT)){S->Fault=TRUE;return;}
 S->PinLow=TRUE;
}
