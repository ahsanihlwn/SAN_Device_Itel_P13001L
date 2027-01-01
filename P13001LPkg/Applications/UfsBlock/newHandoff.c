/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Normal-idle handoff only: no UIC, SMC, reset, HCE write or media command.
 */
#include "newHandoff.h"
#define IE       0x24U
#define HCS      0x30U
#define HCE      0x34U
#define UTRLBA   0x50U
#define UTRLBAU  0x54U
#define UTRLDBR  0x58U
#define UTRLRSR  0x60U
#define UTMRLBA  0x70U
#define UTMRLBAU 0x74U
#define UTMRLDBR 0x78U
#define UTMRLRSR 0x80U
#define STOP_POLLS 10000U
#define POLL_US 100U

static int Refuse(const P13_UFS_HANDOFF_IO *I) {
  I->FailStop(I->Context);
  return 0; /* Reachable only in fault-injection tests. */
}
static int Ready(const P13_UFS_HANDOFF_IO *I) {
  return I->Read(I->Context,8)==0x200U &&
    (I->Read(I->Context,HCE)&1U) &&
    (I->Read(I->Context,HCS)&15U)==15U;
}
static int Idle(const P13_UFS_HANDOFF_IO *I) {
  MTK_U32 Transfer=I->Read(I->Context,UTRLDBR);
  MTK_U32 Task=I->Read(I->Context,UTMRLDBR);
  return Transfer==0 && Task==0;
}
static int Stopped(const P13_UFS_HANDOFF_IO *I) {
  MTK_U32 Transfer=I->Read(I->Context,UTRLRSR);
  MTK_U32 Task=I->Read(I->Context,UTMRLRSR);
  return !(Transfer&1U) && !(Task&1U);
}
int P13UfsEfiHandoff(const P13_UFS_HANDOFF_IO *I,int SoftwareBusy) {
  MTK_U32 Poll;
  if (!I || !I->Read || !I->Write || !I->DelayUs || !I->ArmRecovery ||
      !I->DisarmRecovery || !I->FailStop) return 0;
  /* The guard precedes polling, including a possible stuck hardware timer.
   * It is never petted or disarmed on an uncertain-DMA failure. */
  if (!I->ArmRecovery(I->Context)) return Refuse(I);
  I->Write(I->Context,IE,0);
  if (SoftwareBusy || I->Read(I->Context,IE)!=0 || !Ready(I) || !Idle(I))
    return Refuse(I);
  I->Write(I->Context,UTRLRSR,0);
  I->Write(I->Context,UTMRLRSR,0);
  for (Poll=0;Poll<STOP_POLLS;++Poll) {
    if (Stopped(I)) break;
    I->DelayUs(I->Context,POLL_US);
  }
  if (Poll==STOP_POLLS || !Idle(I) || !Ready(I) || I->Read(I->Context,IE)!=0)
    return Refuse(I);
  /* Only proven idle/stopped lists can lose their backing pages. Clearing
   * both bases also leaves no stale firmware task/request list to restart.
   * Do not restore LK lists: their pages may be reclaimed by the OS too. */
  I->Write(I->Context,UTRLBA,0);I->Write(I->Context,UTRLBAU,0);
  I->Write(I->Context,UTMRLBA,0);I->Write(I->Context,UTMRLBAU,0);
  if (I->Read(I->Context,UTRLBA) || I->Read(I->Context,UTRLBAU) ||
      I->Read(I->Context,UTMRLBA) || I->Read(I->Context,UTMRLBAU) ||
      !Stopped(I) || !Idle(I) || !Ready(I) || I->Read(I->Context,IE)!=0)
    return Refuse(I);
  if (!I->DisarmRecovery(I->Context)) return Refuse(I);
  return 1;
}
