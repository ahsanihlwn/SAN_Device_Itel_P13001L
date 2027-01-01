/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Board-specific ReadyToBoot provider for MT6789 (MT6789 + MT6366 + dual
 * AW87391/AW87559 smart PAs on I2C6) Audio (ACPI\SANI0008, \_SB.AUD0).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT + PlatformTablesDiag
 *   contract before any MMIO. Refuses silently on QEMU / foreign boards with
 *   zero MMIO and zero ACPI changes.
 * - Executes the live-verified AudioEfi002 pre-init sequence before ExitBootServices:
 *     1. MtkAw87391AudioBootPreInit (SCPSYS Audio PD 0x358, INFRACFG audio/I2C6 clocks
 *        & bus protect, GPIOs 15/49/53/142/143/169..172)
 *     2. MtkAw87391AudioClocksInit (APLL2 196.608 MHz + TOPCKGEN audio clocks)
 *     3. MtkAw87391AudioAmpsProbe + MtkAw87391AudioAmpsDisable (detect 0xC1/0x5A on I2C6
 *        0x58/0x59 and keep cleanly muted until Windows MtkAw87391Audio.sys plays)
 *     4. Install strictly disjoint Audio.aml (ACPI\SANI0008, \_SB.AUD0)
 * - Shares marker GUID 9e5c2b14-3a87-4d62-a419-7150bc8e2f08 with volatile
 *   AUDACPI.EFI for mutual idempotency.
 * - Never fails boot if audio hardware probe encounters an error so Touch,
 *   Mali, Battery, BT5.4, Wi-Fi, and OS boot remain completely unaffected.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "../../../Drivers/MT6366_AW87391_Audio/AudioCore/MtkAudioCore.h"
#include "AudioAml.h"

EFI_STATUS MtkAw87391AudioDxeBoardCheck(VOID);

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_AUDIO_ACPI_MARKER;

/* Shared with volatile AUDACPI.EFI (AudioAcpiLoader.c) for mutual idempotency */
STATIC EFI_GUID mAudioMarkerGuid = {
  0x9e5c2b14, 0x3a87, 0x4d62, { 0xa4, 0x19, 0x71, 0x50, 0xbc, 0x8e, 0x2f, 0x08 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

/* Static off-stack state to keep DXE stack usage minimal */
STATIC MTK_AUDIO_STATE mAudioState;

STATIC UINTN RegionBase(MTK_AUDIO_REGION Region) {
  switch (Region) {
    case MTK_AUD_REG_TOPCKGEN: return MTK_AUD_PA_TOPCKGEN;
    case MTK_AUD_REG_INFRACFG: return MTK_AUD_PA_INFRACFG_AO;
    case MTK_AUD_REG_GPIO:     return MTK_AUD_PA_GPIO;
    case MTK_AUD_REG_SCPSYS:   return MTK_AUD_PA_SCPSYS;
    case MTK_AUD_REG_APMIXED:  return MTK_AUD_PA_APMIXEDSYS;
    case MTK_AUD_REG_IMPC:     return MTK_AUD_PA_IMP_IIC_WRAP_C;
    case MTK_AUD_REG_AFE:      return MTK_AUD_PA_AFE;
    case MTK_AUD_REG_SRAM:     return MTK_AUD_PA_SRAM;
    case MTK_AUD_REG_I2C6:     return MTK_AUD_PA_I2C6;
    default:                   return 0U;
  }
}

STATIC uint32_t DxeMmioRead32(void *Ctx, MTK_AUDIO_REGION Region, uint32_t Off) {
  UINTN Base = RegionBase(Region);
  UINT32 Val;
  (VOID)Ctx;
  if (Base == 0U) return 0U;
  Val = MmioRead32(Base + Off);
  __asm__ volatile("dsb sy" ::: "memory");
  return Val;
}

STATIC void DxeMmioWrite32(void *Ctx, MTK_AUDIO_REGION Region, uint32_t Off, uint32_t Val) {
  UINTN Base = RegionBase(Region);
  (VOID)Ctx;
  if (Base == 0U) return;
  __asm__ volatile("dsb st" ::: "memory");
  MmioWrite32(Base + Off, Val);
  __asm__ volatile("dsb sy" ::: "memory");
}

STATIC uint16_t DxeMmioRead16(void *Ctx, MTK_AUDIO_REGION Region, uint32_t Off) {
  UINTN Base = RegionBase(Region);
  UINT16 Val;
  (VOID)Ctx;
  if (Base == 0U) return 0U;
  Val = MmioRead16(Base + Off);
  __asm__ volatile("dsb sy" ::: "memory");
  return Val;
}

STATIC void DxeMmioWrite16(void *Ctx, MTK_AUDIO_REGION Region, uint32_t Off, uint16_t Val) {
  UINTN Base = RegionBase(Region);
  (VOID)Ctx;
  if (Base == 0U) return;
  __asm__ volatile("dsb st" ::: "memory");
  MmioWrite16(Base + Off, Val);
  __asm__ volatile("dsb sy" ::: "memory");
}

STATIC uint8_t DxeMmioRead8(void *Ctx, MTK_AUDIO_REGION Region, uint32_t Off) {
  UINTN Base = RegionBase(Region);
  UINT8 Val;
  (VOID)Ctx;
  if (Base == 0U) return 0U;
  Val = MmioRead8(Base + Off);
  __asm__ volatile("dsb sy" ::: "memory");
  return Val;
}

STATIC void DxeMmioWrite8(void *Ctx, MTK_AUDIO_REGION Region, uint32_t Off, uint8_t Val) {
  UINTN Base = RegionBase(Region);
  (VOID)Ctx;
  if (Base == 0U) return;
  __asm__ volatile("dsb st" ::: "memory");
  MmioWrite8(Base + Off, Val);
  __asm__ volatile("dsb sy" ::: "memory");
}

STATIC void DxeDelayUs(void *Ctx, uint32_t Us) {
  (VOID)Ctx;
  if (Us > 0U) {
    gBS->Stall((UINTN)Us);
  }
}

STATIC VOID EFIAPI InstallAudioTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_AUDIO_ACPI_MARKER *Marker;
  MTK_AUDIO_OPS Ops;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);

  Status = MtkAw87391AudioDxeBoardCheck();
  if (EFI_ERROR(Status)) {
    return;
  }

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  /* Mutual idempotency with volatile AUDACPI.EFI */
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mAudioMarkerGuid, &Existing))) {
    return;
  }

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) {
    return;
  }

  ZeroMem(&Ops, sizeof(Ops));
  Ops.mmio_read32  = DxeMmioRead32;
  Ops.mmio_write32 = DxeMmioWrite32;
  Ops.mmio_read16  = DxeMmioRead16;
  Ops.mmio_write16 = DxeMmioWrite16;
  Ops.mmio_read8   = DxeMmioRead8;
  Ops.mmio_write8  = DxeMmioWrite8;
  Ops.delay_us     = DxeDelayUs;

  MtkAw87391AudioStateInit(&mAudioState, 1u);
  if (!MtkAw87391AudioBootPreInit(&Ops, &mAudioState)) {
    DEBUG((DEBUG_ERROR, "Mtk6366Aw87391AudioAcpiDxe: MtkAw87391AudioBootPreInit failed; skipping ACPI\\SANI0008\n"));
    return;
  }
  (void)MtkAw87391AudioClocksInit(&Ops, &mAudioState, 48000u);
  (void)MtkAw87391AudioAmpsProbe(&Ops, &mAudioState);
  (void)MtkAw87391AudioAmpsDisable(&Ops, &mAudioState);

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) {
    return;
  }

  Marker->Signature = 0x3830445541333150ULL; /* 'MTKAUD08' */
  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mAudioAml, sizeof(mAudioAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) {
    FreePool(Marker);
    return;
  }

  Status = gBS->InstallConfigurationTable(&mAudioMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) {
      FreePool(Marker);
    }
    return;
  }

  DEBUG((DEBUG_INFO,
         "Mtk6366Aw87391AudioAcpiDxe: Audio pre-init done (Amps L=0x%02x R=0x%02x) + ACPI\\SANI0008 installed\n",
         mAudioState.amp_left_id, mAudioState.amp_right_id));
}

EFI_STATUS EFIAPI AudioAcpiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event = NULL;
  (VOID)ImageHandle;
  (VOID)SystemTable;

  return gBS->CreateEventEx(
           EVT_NOTIFY_SIGNAL,
           TPL_CALLBACK,
           InstallAudioTable,
           NULL,
           &gEfiEventReadyToBootGuid,
           &Event
           );
}
