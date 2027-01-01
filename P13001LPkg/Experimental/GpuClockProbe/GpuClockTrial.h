/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_GPU_CLOCK_TRIAL_H
#define P13001L_GPU_CLOCK_TRIAL_H

#include <Uefi.h>

/* Stock clk-mt6789, mtk-scpsys-mt6789 and mt6853_top_offset in fhctl.ko. */
#define TOP_CLK_CFG4      0x10000050U
#define TOP_CLK_CFG4_SET  0x10000054U
#define TOP_CLK_CFG4_CLR  0x10000058U
#define MFGPLL_CON0       0x1000C268U
#define MFGPLL_CON1       0x1000C26CU
#define MFGPLL_CON3       0x1000C274U
#define MAINPLL_CON0      0x1000C340U
#define MAINPLL_CON1      0x1000C344U
#define SPM_PWR_STATUS    0x1000616CU
#define SPM_PWR_STATUS_2  0x10006170U
#define FHCTL_HP_EN       0x1000CE00U
#define FHCTL_MFG_CFG     0x1000CEB4U

#define MFG_PLL_SELECT    BIT18
#define PLL_PCW_CHANGE    BIT31
#define PLL_PCW_MASK      0x003FFFFFU
#define PLL_POSTDIV_SHIFT 24U
#define PLL_POSTDIV_MASK  0x07000000U
#define PLL_RATE_MASK     (PLL_PCW_MASK | PLL_POSTDIV_MASK)
#define P13001L_FHCTL_TRIAL_CAP_HZ 990000000U

/* Rail descriptors from the P13001L stock mt6358-regulator.ko. */
#define VGPU_EN       0x1508U
#define VGPU_SEL      0x1526U
#define VGPU_STATUS   0x1520U
#define VSRAM_GPU_EN  0x1BC8U
#define VSRAM_GPU_SEL 0x1BF4U
#define VSRAM_GPU_DA  0x1BE2U
#define VSRAM_STATUS  0x1BE4U

typedef struct {
  VOID *Context;
  UINT32 (*Read)(VOID *Context, UINTN Address);
  VOID (*Write)(VOID *Context, UINTN Address, UINT32 Value);
  VOID (*Stall)(VOID *Context, UINTN Microseconds);
} GPU_CLOCK_IO;

typedef struct {
  VOID *Context;
  BOOLEAN (*Read)(VOID *Context, UINT16 Address, UINT16 *Value);
  BOOLEAN (*Write)(VOID *Context, UINT16 Address, UINT16 Value);
} GPU_RAIL_IO;

typedef struct {
  UINT32 TopClock;
  UINT32 MainControl;
  UINT32 MainRate;
  UINT32 MfgControl;
  UINT32 MfgRate;
  UINT32 MfgPower;
  UINT32 PowerStatus;
  UINT32 PowerStatus2;
  UINT32 HopEnable;
  UINT32 HopConfig;
} GPU_CLOCK_SNAPSHOT;

typedef struct {
  UINT16 Enable;
  UINT16 Selector;
  UINT16 Status;
} GPU_CLOCK_RAIL;

typedef enum {
  GpuTrialApplied,
  GpuTrialRefused,
  GpuTrialRestored,
  GpuTrialRestoreUnverified
} GPU_CLOCK_TRIAL_RESULT;

typedef struct {
  UINT32 OriginalRate;
  UINT32 SeedRate;
  UINT32 RaisedRate;
  UINT32 LoweredRate;
  UINT32 FinalRate;
  UINT32 UpTransaction;
  UINT32 DownTransaction;
  UINT32 ReleaseTransaction;
  UINT32 UpPcwRate;
  UINT32 DownDividerRate;
  EFI_STATUS TransportStatus;
  BOOLEAN UpAttempted;
  BOOLEAN DownAttempted;
  BOOLEAN BothHopsVerified;
  BOOLEAN ReleaseAttempted;
  GPU_CLOCK_SNAPSHOT AfterUp;
  GPU_CLOCK_SNAPSHOT AfterDown;
  GPU_CLOCK_SNAPSHOT AfterRelease;
} GPU_CLOCK_HOP_REPORT;

VOID GpuClockSnapshot (CONST GPU_CLOCK_IO *Io, GPU_CLOCK_SNAPSHOT *State);
BOOLEAN GpuClockTrialReady (
  CONST GPU_CLOCK_SNAPSHOT *State, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector
  );
GPU_CLOCK_TRIAL_RESULT GpuClockTrialRailRoundtrip (
  CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, UINT32 *VerifiedSteps
  );
GPU_CLOCK_TRIAL_RESULT GpuClockTrialApplyHighOpp (
  CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, UINT32 FrequencyHz, UINT32 *VerifiedWrites
  );
GPU_CLOCK_TRIAL_RESULT GpuClockTrialApply (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector
  );
GPU_CLOCK_TRIAL_RESULT GpuClockTrialApplyOpp (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector, UINT32 FrequencyHz
  );
GPU_CLOCK_TRIAL_RESULT GpuClockPrepareBootFloor (
  CONST GPU_CLOCK_IO *Io, CONST GPU_RAIL_IO *Pmic, GPU_CLOCK_SNAPSHOT *Original
  );
GPU_CLOCK_TRIAL_RESULT GpuClockRestoreBootFloor (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_SNAPSHOT *Original
  );
GPU_CLOCK_TRIAL_RESULT GpuClockTrialHop (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector,
  GPU_CLOCK_HOP_REPORT *Report
  );
GPU_CLOCK_TRIAL_RESULT GpuClockTrialHopWithPeak (
  CONST GPU_CLOCK_IO *Io, CONST GPU_CLOCK_RAIL *Vgpu,
  CONST GPU_CLOCK_RAIL *Vsram, UINT16 VsramActiveSelector,
  UINT32 PeakHz, GPU_CLOCK_HOP_REPORT *Report
  );

#endif
