/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * Bring the reset UFS link on P13001L from the UFS standard POR state
 * (PWM G1 x1, SLOWAUTO) to the hardware-probed HS G3 x2, Series B, FAST
 * profile.  This deliberately follows the attribute ordering and completion
 * rules in the supplied MT6789 Linux kernel:
 *
 *   drivers/scsi/ufs/ufshcd.c:ufshcd_change_power_mode()
 *   drivers/scsi/ufs/ufshcd.c:ufshcd_uic_pwr_ctrl()
 *   drivers/scsi/ufs/ufs-mediatek.c:ufs_mtk_pre_pwr_change()
 *
 * No UTP/SCSI request, DMA descriptor, partition, or media command exists in
 * this application.  It also does not touch MediaTek vendor registers or SMCCC
 * services.  The profile is refused unless this exact board, an idle HCI, the
 * expected POR state, and both ends' G3/x2 capability have been read back.
 */
#include <PiDxe.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "RecoveryGuard.h"
#include "UfsBootQuiet.h"
#include "../Fastboot/BootloaderConfig.h"

extern EFI_GUID gP13001LBootInfoHobGuid;

#define UFS_HC_BASE                     0x11270000U
#define UFS_HCI_VERSION                  0x00000200U
#define UFS_HC_IS                        0x020U
#define UFS_HC_HCS                       0x030U
#define UFS_HC_HCE                       0x034U
#define UFS_HC_UTRLDBR                   0x058U
#define UFS_HC_UTMRLDBR                  0x078U
#define UFS_HC_UICCMD                    0x090U
#define UFS_HC_UICCMDARG1                0x094U
#define UFS_HC_UICCMDARG2                0x098U
#define UFS_HC_UICCMDARG3                0x09CU

/* Standard UFSHCI bits, validated against the supplied kernel ufshci.h. */
#define UFS_HCS_UCRDY                    0x00000008U
#define UFS_HCS_UPMCRS_MASK              0x00000700U
#define UFS_HCS_UPMCRS_LOCAL             0x00000100U
#define UFS_HCE_ENABLE                   0x00000001U
#define UFS_IS_UIC_ERROR                 0x00000004U
#define UFS_IS_UPMS                      0x00000010U
#define UFS_IS_UCCS                      0x00000400U

#define UIC_DME_GET                      0x01U
#define UIC_DME_SET                      0x02U
#define UIC_DME_PEER_GET                 0x03U

/* UniPro attributes from the supplied kernel drivers/scsi/ufs/unipro.h. */
#define PA_AVAILTXDATALANES              0x1520U
#define PA_AVAILRXDATALANES              0x1540U
#define PA_ACTIVETXDATALANES             0x1560U
#define PA_CONNECTEDTXDATALANES          0x1561U
#define PA_TXGEAR                        0x1568U
#define PA_TXTERMINATION                 0x1569U
#define PA_HSSERIES                      0x156AU
#define PA_PWRMODE                       0x1571U
#define PA_ACTIVERXDATALANES             0x1580U
#define PA_CONNECTEDRXDATALANES          0x1581U
#define PA_RXGEAR                        0x1583U
#define PA_RXTERMINATION                 0x1584U
#define PA_MAXRXHSGEAR                   0x1587U
#define PA_PWRMODEUSERDATA0              0x15B0U
#define PA_PWRMODEUSERDATA1              0x15B1U
#define PA_PWRMODEUSERDATA2              0x15B2U
#define PA_PWRMODEUSERDATA3              0x15B3U
#define PA_PWRMODEUSERDATA4              0x15B4U
#define PA_PWRMODEUSERDATA5              0x15B5U
#define DME_LOCAL_FC0_PROTECT_TIMEOUT    0xD041U
#define DME_LOCAL_TC0_REPLAY_TIMEOUT     0xD042U
#define DME_LOCAL_AFC0_REQUEST_TIMEOUT   0xD043U

#define UFS_HS_GEAR                      3U
#define UFS_ACTIVE_LANES                 2U
#define UFS_HS_SERIES_B                  2U
#define UFS_FAST_MODE                    1U
#define UFS_FAST_POWER_MODE              0x11U
#define UFS_POR_POWER_MODE               0x55U
#define UFS_POR_GEAR                     1U
#define UFS_POR_LANES                    1U

#define DL_FC_PROTECTION_TIMEOUT_DEFAULT 8191U
#define DL_TC_REPLAY_TIMEOUT_DEFAULT     65535U
#define DL_AFC_REQUEST_TIMEOUT_DEFAULT   32767U
#define UIC_POLL_COUNT                   10000U

STATIC MTK_GUARD_STATE mGuard;
STATIC BOOLEAN mQuiet;

STATIC MTK_U32
GuardRead (
  MTK_U64 Address,
  VOID    *Context
  )
{
  (VOID)Context;
  return MmioRead32 ((UINTN)Address);
}

STATIC VOID
GuardWrite (
  MTK_U64 Address,
  MTK_U32 Value,
  VOID    *Context
  )
{
  (VOID)Context;
  MmioWrite32 ((UINTN)Address, Value);
  __asm__ volatile ("dsb sy" ::: "memory");
}

STATIC UINT32
R (
  UINT32 Offset
  )
{
  return MmioRead32 (UFS_HC_BASE + Offset);
}

STATIC VOID
W (
  UINT32 Offset,
  UINT32 Value
  )
{
  MmioWrite32 (UFS_HC_BASE + Offset, Value);
  __asm__ volatile ("dsb sy" ::: "memory");
}

STATIC BOOLEAN
WaitBits (
  UINT32 Offset,
  UINT32 Mask,
  UINT32 Value,
  UINTN  Polls
  )
{
  while (Polls-- != 0) {
    if ((R (Offset) & Mask) == Value) {
      return TRUE;
    }
    gBS->Stall (100);
  }
  return FALSE;
}

STATIC EFI_STATUS
ValidateBoard (
  VOID
  )
{
  VOID                         *Hob;
  CONST MTK_BOOT_INFO          *Info;
  CONST VOID                   *Fdt;
  CONST fdt32_t                *Reg;
  INT32                        Node;
  INT32                        Length;
  P13001L_BOOTLOADER_CONFIG    Config;
  EFI_STATUS                   Status;

  Hob = GetFirstGuidHob (&gP13001LBootInfoHobGuid);
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (*Info)) {
    return EFI_NOT_FOUND;
  }
  Info = GET_GUID_HOB_DATA (Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof (*Info)) {
    return EFI_COMPROMISED_DATA;
  }

  Fdt = (CONST VOID *)(UINTN)Info->FdtAddress;
  Status = ReadBootloaderConfig (Fdt, Info->FdtSize, &Config);
  if (EFI_ERROR (Status) || fdt_node_check_compatible (Fdt, 0, "mediatek,MT6789")) {
    return EFI_UNSUPPORTED;
  }
  Node = fdt_path_offset (Fdt, "/soc/ufshci@11270000");
  if (Node < 0 || fdt_node_check_compatible (Fdt, Node, "mediatek,mt8183-ufshci")) {
    return EFI_UNSUPPORTED;
  }
  Reg = fdt_getprop (Fdt, Node, "reg", &Length);
  if (Reg == NULL || Length != 16 || fdt32_to_cpu (Reg[0]) != 0 ||
      fdt32_to_cpu (Reg[1]) != UFS_HC_BASE || fdt32_to_cpu (Reg[2]) != 0 ||
      fdt32_to_cpu (Reg[3]) != 0x2300) {
    return EFI_UNSUPPORTED;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
WaitForCompletion (
  UINT32  Required,
  BOOLEAN *CommandPending
  )
{
  UINTN  Poll;
  UINT32 Interrupt;

  for (Poll = 0; Poll < UIC_POLL_COUNT; ++Poll) {
    Interrupt = R (UFS_HC_IS);
    if ((Interrupt & UFS_IS_UIC_ERROR) != 0) {
      return EFI_DEVICE_ERROR;
    }
    if ((Interrupt & Required) == Required) {
      return EFI_SUCCESS;
    }
    gBS->Stall (100);
  }
  *CommandPending = TRUE;
  return EFI_TIMEOUT;
}

STATIC EFI_STATUS
DmeCommand (
  UINT8   Opcode,
  UINT16  Attribute,
  UINT32  Input,
  UINT32  *Output,
  BOOLEAN PowerMode,
  BOOLEAN *CommandPending
  )
{
  EFI_STATUS  Status;
  UINT32      Required;
  UINT32      Result;

  if ((Opcode != UIC_DME_GET && Opcode != UIC_DME_PEER_GET && Opcode != UIC_DME_SET) ||
      Output == NULL || CommandPending == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  *CommandPending = FALSE;
  if ((R (UFS_HC_HCS) & UFS_HCS_UCRDY) == 0 || R (UFS_HC_UTRLDBR) != 0 ||
      R (UFS_HC_UTMRLDBR) != 0 || (R (UFS_HC_IS) & UFS_IS_UIC_ERROR) != 0) {
    return EFI_NOT_READY;
  }

  Required = UFS_IS_UCCS | (PowerMode ? UFS_IS_UPMS : 0);
  /* IS is W1C; acknowledge only the documented UIC completion bits. */
  if ((R (UFS_HC_IS) & Required) != 0) {
    W (UFS_HC_IS, R (UFS_HC_IS) & Required);
  }
  W (UFS_HC_UICCMDARG1, ((UINT32)Attribute & 0xffffU) << 16);
  W (UFS_HC_UICCMDARG2, 0);
  W (UFS_HC_UICCMDARG3, Input);
  if (!WaitBits (UFS_HC_HCS, UFS_HCS_UCRDY, UFS_HCS_UCRDY, UIC_POLL_COUNT)) {
    return EFI_TIMEOUT;
  }
  W (UFS_HC_UICCMD, Opcode);
  Status = WaitForCompletion (Required, CommandPending);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Result = R (UFS_HC_UICCMDARG2) & 0xffU;
  *Output = R (UFS_HC_UICCMDARG3);
  W (UFS_HC_IS, Required);
  if (Result != 0) {
    return EFI_DEVICE_ERROR;
  }
  if (PowerMode && (R (UFS_HC_HCS) & UFS_HCS_UPMCRS_MASK) != UFS_HCS_UPMCRS_LOCAL) {
    return EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
DmeGet (
  BOOLEAN  Peer,
  UINT16   Attribute,
  UINT32   *Value,
  BOOLEAN  *CommandPending
  )
{
  return DmeCommand (Peer ? UIC_DME_PEER_GET : UIC_DME_GET, Attribute, 0, Value, FALSE,
                     CommandPending);
}

STATIC BOOLEAN
IsAllowedSetAttribute (
  UINT16 Attribute
  )
{
  switch (Attribute) {
    case PA_RXGEAR:
    case PA_ACTIVERXDATALANES:
    case PA_RXTERMINATION:
    case PA_TXGEAR:
    case PA_ACTIVETXDATALANES:
    case PA_TXTERMINATION:
    case PA_HSSERIES:
    case PA_PWRMODEUSERDATA0:
    case PA_PWRMODEUSERDATA1:
    case PA_PWRMODEUSERDATA2:
    case PA_PWRMODEUSERDATA3:
    case PA_PWRMODEUSERDATA4:
    case PA_PWRMODEUSERDATA5:
    case DME_LOCAL_FC0_PROTECT_TIMEOUT:
    case DME_LOCAL_TC0_REPLAY_TIMEOUT:
    case DME_LOCAL_AFC0_REQUEST_TIMEOUT:
    case PA_PWRMODE:
      return TRUE;
    default:
      return FALSE;
  }
}

STATIC EFI_STATUS
DmeSet (
  UINT16   Attribute,
  UINT32   Value,
  BOOLEAN  *CommandPending
  )
{
  UINT32 Output;

  if (!IsAllowedSetAttribute (Attribute)) {
    return EFI_ACCESS_DENIED;
  }
  return DmeCommand (UIC_DME_SET, Attribute, Value, &Output, Attribute == PA_PWRMODE,
                     CommandPending);
}

STATIC VOID
UnsafeStop (
  CONST CHAR16 *Reason
  )
{
  Print (L"UFS profile stopped: %s. Watchdog remains armed; reboot via LK is expected.\r\n", Reason);
  for (;;) {
    __asm__ volatile ("wfe");
  }
}

STATIC EFI_STATUS
ReadRequired (
  BOOLEAN  Peer,
  UINT16   Attribute,
  UINT32   *Value,
  BOOLEAN  *Pending
  )
{
  EFI_STATUS Status;

  *Value = 0;
  Status = DmeGet (Peer, Attribute, Value, Pending);
  if (!mQuiet || EFI_ERROR (Status)) Print (L"GET %04x %08x %r\r\n", Attribute, *Value, Status);
  return Status;
}

STATIC EFI_STATUS
SetRequired (
  UINT16   Attribute,
  UINT32   Value,
  BOOLEAN  *Pending
  )
{
  EFI_STATUS Status;

  Status = DmeSet (Attribute, Value, Pending);
  if (!mQuiet || EFI_ERROR (Status)) Print (L"SET %04x %08x %r\r\n", Attribute, Value, Status);
  return Status;
}

EFI_STATUS
EFIAPI
UefiMain (
  EFI_HANDLE        Image,
  EFI_SYSTEM_TABLE  *Table
  )
{
  STATIC CONST struct {
    UINT16 Attribute;
    UINT32 Value;
  } Setup[] = {
    { PA_RXGEAR,                    UFS_HS_GEAR },
    { PA_ACTIVERXDATALANES,         UFS_ACTIVE_LANES },
    { PA_RXTERMINATION,             1 },
    { PA_TXGEAR,                    UFS_HS_GEAR },
    { PA_ACTIVETXDATALANES,         UFS_ACTIVE_LANES },
    { PA_TXTERMINATION,             1 },
    { PA_HSSERIES,                  UFS_HS_SERIES_B },
    { PA_PWRMODEUSERDATA0,          DL_FC_PROTECTION_TIMEOUT_DEFAULT },
    { PA_PWRMODEUSERDATA1,          DL_TC_REPLAY_TIMEOUT_DEFAULT },
    { PA_PWRMODEUSERDATA2,          DL_AFC_REQUEST_TIMEOUT_DEFAULT },
    { PA_PWRMODEUSERDATA3,          DL_FC_PROTECTION_TIMEOUT_DEFAULT },
    { PA_PWRMODEUSERDATA4,          DL_TC_REPLAY_TIMEOUT_DEFAULT },
    { PA_PWRMODEUSERDATA5,          DL_AFC_REQUEST_TIMEOUT_DEFAULT },
    { DME_LOCAL_FC0_PROTECT_TIMEOUT, DL_FC_PROTECTION_TIMEOUT_DEFAULT },
    { DME_LOCAL_TC0_REPLAY_TIMEOUT,  DL_TC_REPLAY_TIMEOUT_DEFAULT },
    { DME_LOCAL_AFC0_REQUEST_TIMEOUT, DL_AFC_REQUEST_TIMEOUT_DEFAULT }
  };
  EFI_STATUS  Status;
  UINT32      TxGear;
  UINT32      RxGear;
  UINT32      TxLanes;
  UINT32      RxLanes;
  UINT32      Series;
  UINT32      PowerMode;
  UINT32      LocalTxLanes;
  UINT32      LocalRxLanes;
  UINT32      LocalMaxHsGear;
  UINT32      PeerTxLanes;
  UINT32      PeerRxLanes;
  UINT32      PeerMaxHsGear;
  UINT32      ConnectedTxLanes;
  UINT32      ConnectedRxLanes;
  UINT32      UicPa;
  UINT32      UicDl;
  UINT32      UicNl;
  UINT32      UicTl;
  UINT32      UicDme;
  UINTN       Index;
  BOOLEAN     Pending;

  mQuiet = P13001LUfsQuietRequested (Image);
  (VOID)Table;
  Status = ValidateBoard ();
  if (EFI_ERROR (Status)) {
    Print (L"UFS profile board gate %r\r\n", Status);
    return Status;
  }
  Print (L"UFS profile preflight VER %08x HCS %08x HCE %08x IS %08x UTRLDBR %08x UTMRLDBR %08x\r\n",
         R (8), R (UFS_HC_HCS), R (UFS_HC_HCE), R (UFS_HC_IS), R (UFS_HC_UTRLDBR),
         R (UFS_HC_UTMRLDBR));
  if (R (8) != UFS_HCI_VERSION || (R (UFS_HC_HCE) & UFS_HCE_ENABLE) == 0 ||
      R (UFS_HC_UTRLDBR) != 0 || R (UFS_HC_UTMRLDBR) != 0 ||
      (R (UFS_HC_HCS) & UFS_HCS_UCRDY) == 0) {
    Print (L"UFS profile preflight gate rejected; no link attributes changed.\r\n");
    return EFI_NOT_READY;
  }
  if (!MtkGuardArm (&mGuard, 31, GuardRead, GuardWrite, NULL)) {
    Print (L"UFS profile recovery guard did not arm; no link attributes changed.\r\n");
    return EFI_DEVICE_ERROR;
  }

  /* UFSWAKE already recorded/consumed the startup PHY error.  Error-code
   * registers are clear-on-read: capture all of them and refuse any new
   * detail before acknowledging only the pending UIC_ERROR interrupt. */
  if ((R (UFS_HC_IS) & UFS_IS_UIC_ERROR) != 0) {
    UicPa = R (0x38); UicDl = R (0x3c); UicNl = R (0x40);
    UicTl = R (0x44); UicDme = R (0x48);
    Print (L"Pending UIC detail PA %08x DL %08x NL %08x TL %08x DME %08x\r\n",
           UicPa, UicDl, UicNl, UicTl, UicDme);
    if ((UicPa | UicDl | UicNl | UicTl | UicDme) != 0) {
      Print (L"UIC error detail present; refusing profile.\r\n");
      MtkGuardDisarm (&mGuard, GuardRead, GuardWrite, NULL);
      return EFI_DEVICE_ERROR;
    }
    W (UFS_HC_IS, UFS_IS_UIC_ERROR);
    gBS->Stall (1000);
    if ((R (UFS_HC_IS) & UFS_IS_UIC_ERROR) != 0) {
      Print (L"UIC error recurred after acknowledge; refusing profile.\r\n");
      MtkGuardDisarm (&mGuard, GuardRead, GuardWrite, NULL);
      return EFI_DEVICE_ERROR;
    }
    Print (L"Pending UIC interrupt acknowledged; proceeding with preflight.\r\n");
  }

  Print (L"P13001L UFS guarded HS G3x2 profile; no media commands.\r\n");
  Pending = FALSE;
  Status = ReadRequired (FALSE, PA_TXGEAR, &TxGear, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_RXGEAR, &RxGear, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_ACTIVETXDATALANES, &TxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_ACTIVERXDATALANES, &RxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_HSSERIES, &Series, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_PWRMODE, &PowerMode, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_AVAILTXDATALANES, &LocalTxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_AVAILRXDATALANES, &LocalRxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_MAXRXHSGEAR, &LocalMaxHsGear, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_CONNECTEDTXDATALANES, &ConnectedTxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (FALSE, PA_CONNECTEDRXDATALANES, &ConnectedRxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (TRUE, PA_AVAILTXDATALANES, &PeerTxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (TRUE, PA_AVAILRXDATALANES, &PeerRxLanes, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;
  Status = ReadRequired (TRUE, PA_MAXRXHSGEAR, &PeerMaxHsGear, &Pending);
  if (EFI_ERROR (Status)) goto PreflightFail;

  if (TxGear != UFS_POR_GEAR || RxGear != UFS_POR_GEAR ||
      TxLanes != UFS_POR_LANES || RxLanes != UFS_POR_LANES || Series != 1 ||
      PowerMode != UFS_POR_POWER_MODE || LocalTxLanes < UFS_ACTIVE_LANES ||
      LocalRxLanes < UFS_ACTIVE_LANES || LocalMaxHsGear < UFS_HS_GEAR ||
      ConnectedTxLanes < UFS_ACTIVE_LANES || ConnectedRxLanes < UFS_ACTIVE_LANES ||
      PeerTxLanes < UFS_ACTIVE_LANES || PeerRxLanes < UFS_ACTIVE_LANES ||
      PeerMaxHsGear < UFS_HS_GEAR) {
    Print (L"Refusing profile: POR state/capability gate did not match.\r\n");
    MtkGuardDisarm (&mGuard, GuardRead, GuardWrite, NULL);
    return EFI_UNSUPPORTED;
  }

  /* The exact generic-kernel set order.  G3 intentionally needs no G4 adaptation write. */
  for (Index = 0; Index < sizeof (Setup) / sizeof (Setup[0]); ++Index) {
    Pending = FALSE;
    Status = SetRequired (Setup[Index].Attribute, Setup[Index].Value, &Pending);
    if (EFI_ERROR (Status)) {
      UnsafeStop (Pending ? L"UIC setup command timed out" : L"UIC setup command failed");
    }
  }
  Pending = FALSE;
  Status = SetRequired (PA_PWRMODE, UFS_FAST_POWER_MODE, &Pending);
  if (EFI_ERROR (Status)) {
    UnsafeStop (Pending ? L"power-mode completion timed out" : L"power-mode transition failed");
  }

  /* Readback is mandatory before releasing recovery protection. */
  Status = ReadRequired (FALSE, PA_TXGEAR, &TxGear, &Pending);
  if (EFI_ERROR (Status)) UnsafeStop (L"post-profile TX gear read failed");
  Status = ReadRequired (FALSE, PA_RXGEAR, &RxGear, &Pending);
  if (EFI_ERROR (Status)) UnsafeStop (L"post-profile RX gear read failed");
  Status = ReadRequired (FALSE, PA_ACTIVETXDATALANES, &TxLanes, &Pending);
  if (EFI_ERROR (Status)) UnsafeStop (L"post-profile TX lane read failed");
  Status = ReadRequired (FALSE, PA_ACTIVERXDATALANES, &RxLanes, &Pending);
  if (EFI_ERROR (Status)) UnsafeStop (L"post-profile RX lane read failed");
  Status = ReadRequired (FALSE, PA_HSSERIES, &Series, &Pending);
  if (EFI_ERROR (Status)) UnsafeStop (L"post-profile series read failed");
  Status = ReadRequired (FALSE, PA_PWRMODE, &PowerMode, &Pending);
  if (EFI_ERROR (Status)) UnsafeStop (L"post-profile power mode read failed");
  if (TxGear != UFS_HS_GEAR || RxGear != UFS_HS_GEAR || TxLanes != UFS_ACTIVE_LANES ||
      RxLanes != UFS_ACTIVE_LANES || Series != UFS_HS_SERIES_B ||
      PowerMode != UFS_FAST_POWER_MODE) {
    UnsafeStop (L"post-profile values did not match HS G3x2 FAST");
  }
  if (!MtkGuardDisarm (&mGuard, GuardRead, GuardWrite, NULL)) {
    return EFI_DEVICE_ERROR;
  }
  Print (L"UFS HS G3x2 Series B FAST verified; watchdog disarmed.\r\n");
  return EFI_SUCCESS;

PreflightFail:
  if (Pending) {
    UnsafeStop (L"preflight UIC command timed out");
  }
  MtkGuardDisarm (&mGuard, GuardRead, GuardWrite, NULL);
  return Status;
}
