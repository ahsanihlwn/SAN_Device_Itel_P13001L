/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "GpuClockTrial.h"
#include "FhctlQuery.h"
#include "P13001LGpuOpp.h"

#define MFG_POWER_MASK    0x3CU
#define MFG_HOP_CHANNEL   (1U << P13001L_FHCTL_PLL_ID)
#define MFG_HOP_MODE      (BIT0 | BIT1 | BIT2)
#define MFG_HOP_DFS_MODE  (BIT0 | BIT2)

#define EXPECTED_TOP_CLK  0x01020000U
#define LK_MFG_RATE       0x031E0000U
#define LK_MAIN_RATE      0x00150000U
#define SELECTOR_850MV    0x38U
#define SELECTOR_856250UV 0x39U
#define SELECTOR_MASK     0x7FU
#define TRIAL_RAIL_UV     850000U
#define RAIL_STEP_UV      6250U
#define MAX_STOCK_RAIL_UV 900000U
#define TRIAL_GPU_HZ      700000000U
#define TRIAL_HOP_LOW_HZ  390000000U
#define TRIAL_HOP_HIGH_HZ 519000000U

STATIC UINT32
NominalMfgRate (UINT32 FrequencyHz)
{
  return P13001LNominalMfgRate (FrequencyHz, TRIAL_RAIL_UV, TRIAL_RAIL_UV);
}

VOID
GpuClockSnapshot (CONST GPU_CLOCK_IO *Io, GPU_CLOCK_SNAPSHOT *State)
{
  State->TopClock = Io->Read (Io->Context, TOP_CLK_CFG4);
  State->MainControl = Io->Read (Io->Context, MAINPLL_CON0);
  State->MainRate = Io->Read (Io->Context, MAINPLL_CON1);
  State->MfgControl = Io->Read (Io->Context, MFGPLL_CON0);
  State->MfgRate = Io->Read (Io->Context, MFGPLL_CON1);
  State->MfgPower = Io->Read (Io->Context, MFGPLL_CON3);
  State->PowerStatus = Io->Read (Io->Context, SPM_PWR_STATUS);
  State->PowerStatus2 = Io->Read (Io->Context, SPM_PWR_STATUS_2);
  State->HopEnable = Io->Read (Io->Context, FHCTL_HP_EN);
  State->HopConfig = Io->Read (Io->Context, FHCTL_MFG_CFG);
}

STATIC BOOLEAN
ClockPathReleased (CONST GPU_CLOCK_SNAPSHOT *State)
{
  return State->MfgControl != MAX_UINT32 && (State->MfgControl & BIT0) != 0 &&
         (State->MfgPower & (BIT0 | BIT1)) == BIT0 &&
         ((State->PowerStatus | State->PowerStatus2) & MFG_POWER_MASK) == 0 &&
         (State->HopEnable & MFG_HOP_CHANNEL) == 0;
}

STATIC BOOLEAN
ClockPathIdle (CONST GPU_CLOCK_SNAPSHOT *State)
{
  return ClockPathReleased (State) && (State->HopConfig & MFG_HOP_MODE) == 0;
}

STATIC BOOLEAN
ParkedClockReady (CONST GPU_CLOCK_SNAPSHOT *State)
{
  return State->TopClock == EXPECTED_TOP_CLK && ClockPathIdle (State) &&
         State->MainControl != MAX_UINT32 && (State->MainControl & BIT0) != 0 &&
         (State->MainRate & PLL_RATE_MASK) == LK_MAIN_RATE &&
         (State->MfgRate & PLL_RATE_MASK) == LK_MFG_RATE;
}

STATIC BOOLEAN
ParkedTrialReady (
  CONST GPU_CLOCK_SNAPSHOT *State, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector
  )
{
  return ParkedClockReady (State) &&
         (Vgpu->Enable & Vgpu->Status & Vsram->Enable & Vsram->Status & BIT0) != 0 &&
         (Vgpu->Selector & SELECTOR_MASK) == SELECTOR_850MV &&
         (Vsram->Selector & SELECTOR_MASK) == SELECTOR_850MV &&
         ((VsramActiveSelector >> 8) & SELECTOR_MASK) == SELECTOR_850MV;
}

BOOLEAN
GpuClockTrialReady (
  CONST GPU_CLOCK_SNAPSHOT *State, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector
  )
{
  return NominalMfgRate (TRIAL_GPU_HZ) != 0 && ParkedTrialReady (State, Vgpu, Vsram, VsramActiveSelector);
}

STATIC BOOLEAN
ReadEnabledRailSelectors (CONST GPU_RAIL_IO *Pmic, UINT16 *Vgpu, UINT16 *Vsram)
{
  STATIC CONST UINT16 EnableAndStatus[] = { VGPU_EN, VGPU_STATUS, VSRAM_GPU_EN, VSRAM_STATUS };
  UINT16 Value;

  for (UINTN Index = 0; Index < ARRAY_SIZE (EnableAndStatus); ++Index) {
    if (!Pmic->Read (Pmic->Context, EnableAndStatus[Index], &Value) || Value == MAX_UINT16 ||
        (Value & BIT0) == 0) {
      return FALSE;
    }
  }
  /* The stock VGPU DA selector aliases its write register. VSRAM has a
     separate active selector at bits 14:8 of VSRAM_GPU_DA. */
  return Pmic->Read (Pmic->Context, VGPU_SEL, Vgpu) && *Vgpu != MAX_UINT16 &&
         Pmic->Read (Pmic->Context, VSRAM_GPU_SEL, Vsram) && *Vsram != MAX_UINT16 &&
         Pmic->Read (Pmic->Context, VSRAM_GPU_DA, &Value) && Value != MAX_UINT16 &&
         ((Value >> 8) & SELECTOR_MASK) == (*Vsram & SELECTOR_MASK);
}

STATIC BOOLEAN
ChangeRailSelector (
  CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, UINT16 Register, UINT16 Selector,
  UINT16 *Vgpu, UINT16 *Vsram
  )
{
  GPU_CLOCK_SNAPSHOT Clock;
  UINT16 *Target = Register == VGPU_SEL ? Vgpu : Vsram;
  UINT16 ObservedGpu, ObservedSram;

  *Target = (UINT16)((*Target & ~SELECTOR_MASK) | Selector);
  if (!Pmic->Write (Pmic->Context, Register, *Target)) {
    return FALSE;
  }
  Io->Stall (Io->Context, 25);
  GpuClockSnapshot (Io, &Clock);
  return ParkedClockReady (&Clock) && ReadEnabledRailSelectors (Pmic, &ObservedGpu, &ObservedSram) &&
         ObservedGpu == *Vgpu && ObservedSram == *Vsram;
}

GPU_CLOCK_TRIAL_RESULT
GpuClockTrialRailRoundtrip (CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, UINT32 *VerifiedSteps)
{
  /* The first stock OPP over 850 mV is 1003 MHz at 856.25 mV per rail.
     Keep the GPU parked throughout. Raise SRAM before core, lower core
     before SRAM, matching the stock driver. */
  STATIC CONST struct {
    UINT16 Register;
    UINT16 Selector;
  } Steps[] = {
    { VSRAM_GPU_SEL, SELECTOR_856250UV }, { VGPU_SEL, SELECTOR_856250UV },
    { VGPU_SEL, SELECTOR_850MV },       { VSRAM_GPU_SEL, SELECTOR_850MV }
  };
  GPU_CLOCK_SNAPSHOT Clock;
  UINT16 Gpu, Sram;

  *VerifiedSteps = 0;
  GpuClockSnapshot (Io, &Clock);
  if (!ParkedClockReady (&Clock) || !ReadEnabledRailSelectors (Pmic, &Gpu, &Sram) ||
      (Gpu & SELECTOR_MASK) != SELECTOR_850MV || (Sram & SELECTOR_MASK) != SELECTOR_850MV) {
    return GpuTrialRefused;
  }

  for (UINTN Index = 0; Index < ARRAY_SIZE (Steps); ++Index) {
    if (!ChangeRailSelector (Io, Pmic, Steps[Index].Register, Steps[Index].Selector, &Gpu, &Sram)) {
      return GpuTrialRestoreUnverified;
    }
    ++*VerifiedSteps;
  }
  return GpuTrialApplied;
}

STATIC VOID
WritePllRate (CONST GPU_CLOCK_IO *Io, UINT32 Rate)
{
  /* MTK clk-pll direct path writes CON1 and then sets the PCW latch bit. */
  Io->Write (Io->Context, MFGPLL_CON1, Rate & ~PLL_PCW_CHANGE);
  Io->Write (Io->Context, MFGPLL_CON1, Rate | PLL_PCW_CHANGE);
  Io->Stall (Io->Context, 20);
}

STATIC BOOLEAN
PllRateMatches (UINT32 Actual, UINT32 Expected)
{
  return Actual != MAX_UINT32 && ((Actual ^ Expected) & ~PLL_PCW_CHANGE) == 0;
}

STATIC GPU_CLOCK_TRIAL_RESULT
RestoreParkedClock (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_SNAPSHOT *Original,
  BOOLEAN SelectionAttempted
  )
{
  GPU_CLOCK_SNAPSHOT Current;

  GpuClockSnapshot (Io, &Current);
  if (SelectionAttempted && ClockPathIdle (&Current) &&
      Current.TopClock != MAX_UINT32 && (Current.TopClock & MFG_PLL_SELECT) != 0) {
    Io->Write (Io->Context, TOP_CLK_CFG4_CLR, MFG_PLL_SELECT);
    GpuClockSnapshot (Io, &Current);
  }
  if (!ClockPathIdle (&Current) || Current.TopClock != Original->TopClock) {
    return GpuTrialRestoreUnverified;
  }
  WritePllRate (Io, Original->MfgRate);
  GpuClockSnapshot (Io, &Current);
  return ClockPathIdle (&Current) && Current.TopClock == Original->TopClock &&
         PllRateMatches (Current.MfgRate, Original->MfgRate) &&
         PllRateMatches (Current.MainRate, Original->MainRate)
         ? GpuTrialRestored : GpuTrialRestoreUnverified;
}

STATIC GPU_CLOCK_TRIAL_RESULT
ApplyParkedRate (CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_SNAPSHOT *Original, UINT32 Target)
{
  GPU_CLOCK_SNAPSHOT Current;

  Target |= Original->MfgRate & ~PLL_RATE_MASK;
  WritePllRate (Io, Target);
  GpuClockSnapshot (Io, &Current);
  if (!ClockPathIdle (&Current) || Current.TopClock != Original->TopClock ||
      !PllRateMatches (Current.MfgRate, Target)) {
    return RestoreParkedClock (Io, Original, FALSE);
  }

  /* The stock mux uses bit 18 of CLK_CFG_4 via its SET/CLR aliases. */
  Io->Write (Io->Context, TOP_CLK_CFG4_SET, MFG_PLL_SELECT);
  GpuClockSnapshot (Io, &Current);
  if (!ClockPathIdle (&Current) || Current.TopClock != (Original->TopClock | MFG_PLL_SELECT) ||
      !PllRateMatches (Current.MfgRate, Target)) {
    return RestoreParkedClock (Io, Original, TRUE);
  }
  return GpuTrialApplied;
}

GPU_CLOCK_TRIAL_RESULT
GpuClockTrialApplyOpp (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector, UINT32 FrequencyHz
  )
{
  GPU_CLOCK_SNAPSHOT Original;
  UINT32 Target = NominalMfgRate (FrequencyHz);

  GpuClockSnapshot (Io, &Original);
  if (Target == 0 || !ParkedTrialReady (&Original, Vgpu, Vsram, VsramActiveSelector)) {
    return GpuTrialRefused;
  }
  return ApplyParkedRate (Io, &Original, Target);
}

GPU_CLOCK_TRIAL_RESULT
GpuClockPrepareBootFloor (
  CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, GPU_CLOCK_SNAPSHOT *Original
  )
{
  GPU_CLOCK_SNAPSHOT Current;
  UINT16 Vgpu, Vsram, ConfirmGpu, ConfirmVsram;
  CONST UINT32 Rate = NominalMfgRate (TRIAL_HOP_LOW_HZ);

  GpuClockSnapshot (Io, &Current);
  if (Rate == 0 || !ParkedClockReady (&Current) ||
      !ReadEnabledRailSelectors (Pmic, &Vgpu, &Vsram) ||
      !ReadEnabledRailSelectors (Pmic, &ConfirmGpu, &ConfirmVsram) ||
      Vgpu != ConfirmGpu || Vsram != ConfirmVsram ||
      (Vgpu & SELECTOR_MASK) != SELECTOR_850MV || (Vsram & SELECTOR_MASK) != SELECTOR_850MV) {
    return GpuTrialRefused;
  }

  GpuClockSnapshot (Io, Original);
  if (!ParkedClockReady (Original) || Original->MfgRate != Current.MfgRate) {
    return GpuTrialRefused;
  }
  return ApplyParkedRate (Io, Original, Rate);
}

GPU_CLOCK_TRIAL_RESULT
GpuClockRestoreBootFloor (CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_SNAPSHOT *Original)
{
  GPU_CLOCK_SNAPSHOT Current;

  GpuClockSnapshot (Io, &Current);
  if (!ParkedClockReady (Original) || !ClockPathIdle (&Current) ||
      Current.TopClock != (Original->TopClock | MFG_PLL_SELECT) ||
      !PllRateMatches (Current.MainRate, Original->MainRate) ||
      !PllRateMatches (Current.MfgRate, NominalMfgRate (TRIAL_HOP_LOW_HZ))) {
    return GpuTrialRestoreUnverified;
  }
  return RestoreParkedClock (Io, Original, TRUE);
}

GPU_CLOCK_TRIAL_RESULT
GpuClockTrialApplyHighOpp (CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, UINT32 FrequencyHz, UINT32 *VerifiedWrites)
{
  CONST P13001L_GPU_OPP *Opp = P13001LFindNominalGpuOpp (FrequencyHz);
  GPU_CLOCK_SNAPSHOT Clock;
  UINT16 Gpu, Sram, RequiredSelector;
  UINT32 Rate;

  *VerifiedWrites = 0;
  if (Opp == NULL || Opp->VgpuUv != Opp->VsramUv || Opp->VgpuUv <= TRIAL_RAIL_UV ||
      Opp->VgpuUv > MAX_STOCK_RAIL_UV || (Opp->VgpuUv - TRIAL_RAIL_UV) % RAIL_STEP_UV != 0) {
    return GpuTrialRefused;
  }
  RequiredSelector = (UINT16)(SELECTOR_850MV + (Opp->VgpuUv - TRIAL_RAIL_UV) / RAIL_STEP_UV);
  Rate = P13001LNominalMfgRate (FrequencyHz, Opp->VgpuUv, Opp->VsramUv);
  GpuClockSnapshot (Io, &Clock);
  if (Rate == 0 || !ParkedClockReady (&Clock) || !ReadEnabledRailSelectors (Pmic, &Gpu, &Sram) ||
      (Gpu & SELECTOR_MASK) != SELECTOR_850MV || (Sram & SELECTOR_MASK) != SELECTOR_850MV) {
    return GpuTrialRefused;
  }

  for (UINT16 Selector = SELECTOR_850MV + 1; Selector <= RequiredSelector; ++Selector) {
    if (!ChangeRailSelector (Io, Pmic, VSRAM_GPU_SEL, Selector, &Gpu, &Sram)) {
      return GpuTrialRestoreUnverified;
    }
    ++*VerifiedWrites;
    if (!ChangeRailSelector (Io, Pmic, VGPU_SEL, Selector, &Gpu, &Sram)) {
      return GpuTrialRestoreUnverified;
    }
    ++*VerifiedWrites;
  }
  GpuClockSnapshot (Io, &Clock);
  if (!ParkedClockReady (&Clock) || ApplyParkedRate (Io, &Clock, Rate) != GpuTrialApplied) {
    /* An ambiguous PLL or PMIC operation requires a cold restart. */
    return GpuTrialRestoreUnverified;
  }
  return GpuTrialApplied;
}

GPU_CLOCK_TRIAL_RESULT
GpuClockTrialApply (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector
  )
{
  return GpuClockTrialApplyOpp (Io, Vgpu, Vsram, VsramActiveSelector, TRIAL_GPU_HZ);
}

STATIC BOOLEAN
ParkedAtRate (
  CONST GPU_CLOCK_SNAPSHOT *Current, CONST GPU_CLOCK_SNAPSHOT *Original,
  UINT32 Rate, BOOLEAN AfterFhctl
  )
{
  UINT32 Mode = Current->HopConfig & MFG_HOP_MODE;

  /* DFS can leave its mode configured after HP_EN gives the PLL back to
     APMIXEDSYS. Accept that state only for an acknowledged FHCTL hop. The
     direct-write path still requires the idle mode. */
  return ClockPathReleased (Current) && (Mode == 0 || (AfterFhctl && Mode == MFG_HOP_DFS_MODE)) &&
         ((Current->HopConfig ^ Original->HopConfig) & ~MFG_HOP_MODE) == 0 &&
         Current->TopClock == Original->TopClock &&
         PllRateMatches (Current->MfgRate, Rate) && PllRateMatches (Current->MainRate, Original->MainRate);
}

STATIC BOOLEAN
FhctlChannelIdle (CONST GPU_CLOCK_IO *Io)
{
  return (Io->Read (Io->Context, P13001L_FHCTL_SEND) & P13001L_FHCTL_TX_MASK) == 0 &&
         (Io->Read (Io->Context, P13001L_FHCTL_RECEIVE) & P13001L_FHCTL_RX_MASK) == 0;
}

STATIC EFI_STATUS
ChangeParkedPostdivider (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_SNAPSHOT *Original,
  UINT32 Before, UINT32 After, GPU_CLOCK_SNAPSHOT *State
  )
{
  GpuClockSnapshot (Io, State);
  if (!ParkedAtRate (State, Original, Before, TRUE) || !FhctlChannelIdle (Io)) {
    return EFI_NOT_READY;
  }

  /* The stock AP driver preserves PCW and changes only CON1[26:24]. */
  Io->Write (Io->Context, MFGPLL_CON1,
             (State->MfgRate & ~PLL_POSTDIV_MASK) | (After & PLL_POSTDIV_MASK));
  Io->Stall (Io->Context, 20);
  GpuClockSnapshot (Io, State);
  return ParkedAtRate (State, Original, After, TRUE) ? EFI_SUCCESS : EFI_PROTOCOL_ERROR;
}

GPU_CLOCK_TRIAL_RESULT
GpuClockTrialHopWithPeak (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector,
  UINT32 PeakHz, GPU_CLOCK_HOP_REPORT *Report
  )
{
  GPU_CLOCK_SNAPSHOT Original, Current;
  CONST UINT32 Low = NominalMfgRate (TRIAL_HOP_LOW_HZ);
  CONST UINT32 High = NominalMfgRate (PeakHz);
  CONST BOOLEAN ChangeDivider = ((Low ^ High) & PLL_POSTDIV_MASK) != 0;
  UINT32 Tag;
  UINT32 Seed;
  UINT32 Peak;
  UINT32 Intermediate;
  GPU_CLOCK_TRIAL_RESULT Restored;

  *Report = (GPU_CLOCK_HOP_REPORT){ 0 };
  Report->TransportStatus = EFI_NOT_STARTED;
  GpuClockSnapshot (Io, &Original);
  Report->OriginalRate = Original.MfgRate;
  if (Low == 0 || High == 0 || PeakHz <= TRIAL_HOP_LOW_HZ || PeakHz > P13001L_FHCTL_TRIAL_CAP_HZ ||
      (High & PLL_POSTDIV_MASK) > (Low & PLL_POSTDIV_MASK) ||
      !ParkedTrialReady (&Original, Vgpu, Vsram, VsramActiveSelector)) {
    return GpuTrialRefused;
  }
  Report->TransportStatus = P13001LQueryFhctlTransactionId (Io, &Tag);
  GpuClockSnapshot (Io, &Current);
  if (!ParkedAtRate (&Current, &Original, Original.MfgRate, FALSE)) {
    return GpuTrialRestoreUnverified;
  }
  if (EFI_ERROR (Report->TransportStatus)) {
    return GpuTrialRefused;
  }

  /* LK programs about 390 MHz with a different postdivider. Seed the stock
     divider once while parked. Only FHCTL changes the PCW during the hops. */
  Seed = (Original.MfgRate & ~PLL_RATE_MASK) | Low;
  Peak = (Original.MfgRate & ~PLL_RATE_MASK) | High;
  Intermediate = (Peak & ~PLL_POSTDIV_MASK) | (Seed & PLL_POSTDIV_MASK);
  WritePllRate (Io, Seed);
  GpuClockSnapshot (Io, &Current);
  if (!ParkedAtRate (&Current, &Original, Seed, FALSE)) {
    Restored = RestoreParkedClock (Io, &Original, FALSE);
    Report->FinalRate = Io->Read (Io->Context, MFGPLL_CON1);
    return Restored;
  }
  Report->SeedRate = Current.MfgRate;
  Report->UpTransaction = Tag ^ 1U;
  Report->UpAttempted = TRUE;
  Report->TransportStatus = P13001LHopFhctlMfgPcw (Io, High, (UINT8)Report->UpTransaction, &Report->UpPcwRate);
  GpuClockSnapshot (Io, &Report->AfterUp);
  if (EFI_ERROR (Report->TransportStatus) || !ParkedAtRate (&Report->AfterUp, &Original, Intermediate, TRUE)) {
    Report->FinalRate = Report->AfterUp.MfgRate;
    return GpuTrialRestoreUnverified;
  }
  if (ChangeDivider) {
    Report->TransportStatus = ChangeParkedPostdivider (Io, &Original, Intermediate, Peak, &Report->AfterUp);
    if (EFI_ERROR (Report->TransportStatus)) {
      Report->FinalRate = Report->AfterUp.MfgRate;
      return GpuTrialRestoreUnverified;
    }
  }
  Report->RaisedRate = Report->AfterUp.MfgRate;
  Report->DownTransaction = Report->UpTransaction ^ 3U;
  Report->DownAttempted = TRUE;
  if (ChangeDivider) {
    Report->TransportStatus = ChangeParkedPostdivider (Io, &Original, Peak, Intermediate, &Report->AfterDown);
    if (EFI_ERROR (Report->TransportStatus)) {
      Report->FinalRate = Report->AfterDown.MfgRate;
      return GpuTrialRestoreUnverified;
    }
    Report->DownDividerRate = Report->AfterDown.MfgRate;
  }
  Report->TransportStatus = P13001LHopFhctlMfgPcw (Io, Low, (UINT8)Report->DownTransaction, &Report->LoweredRate);
  GpuClockSnapshot (Io, &Report->AfterDown);
  if (EFI_ERROR (Report->TransportStatus) || !ParkedAtRate (&Report->AfterDown, &Original, Seed, TRUE)) {
    Report->FinalRate = Report->AfterDown.MfgRate;
    return GpuTrialRestoreUnverified;
  }
  Report->BothHopsVerified = TRUE;

  GpuClockSnapshot (Io, &Current);
  if (!ParkedAtRate (&Current, &Original, Seed, TRUE) || !FhctlChannelIdle (Io)) {
    Report->TransportStatus = EFI_NOT_READY;
    Report->FinalRate = Current.MfgRate;
    return GpuTrialRestoreUnverified;
  }
  if ((Current.HopConfig & MFG_HOP_MODE) == MFG_HOP_DFS_MODE) {
    /* The stock MCUPM SSC-disable handler clears the three mode bits
       and releases HP_EN. Use it only after both parked hops verified. */
    Report->ReleaseTransaction = Report->DownTransaction ^ 1U;
    Report->ReleaseAttempted = TRUE;
    Report->TransportStatus = P13001LDisableFhctlMfgSsc (Io, (UINT8)Report->ReleaseTransaction);
    GpuClockSnapshot (Io, &Report->AfterRelease);
    Report->FinalRate = Report->AfterRelease.MfgRate;
    if (EFI_ERROR (Report->TransportStatus)) {
      return GpuTrialRestoreUnverified;
    }
    if (!ParkedAtRate (&Report->AfterRelease, &Original, Seed, FALSE) || !FhctlChannelIdle (Io)) {
      Report->TransportStatus = EFI_PROTOCOL_ERROR;
      return GpuTrialRestoreUnverified;
    }
  }

  Restored = RestoreParkedClock (Io, &Original, FALSE);
  Report->FinalRate = Io->Read (Io->Context, MFGPLL_CON1);
  return Restored == GpuTrialRestored ? GpuTrialApplied : Restored;
}

GPU_CLOCK_TRIAL_RESULT
GpuClockTrialHop (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector,
  GPU_CLOCK_HOP_REPORT *Report
  )
{
  return GpuClockTrialHopWithPeak (Io, Vgpu, Vsram, VsramActiveSelector, TRIAL_HOP_HIGH_HZ, Report);
}
