/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 top reset generator. Timeout encoding and keys were checked against
 * stock mtk_wdt.ko and the pinned MediaTek kernel reference. This is reset-only:
 * IRQ and dual-stage mode are disabled. No PMIC, RTC or storage access.
 */
#include "RecoveryGuard.h"
#define MODE_KEY 0x22000000U
#define CHANGED_BITS 0x4dU /* enable, external reset, IRQ, dual mode */

static int Valid(const MTK_GUARD_STATE *S) {return S && S->Magic==MTK_GUARD_MAGIC && S->Version==1 && S->Armed==1;}
int MtkGuardArm(MTK_GUARD_STATE *S,MTK_U32 Seconds,MTK_GUARD_READ Read,MTK_GUARD_WRITE Write,void *Context) {
  MTK_U32 Mode,Marker;
  if (!S || !Read || !Write || Seconds<1 || Seconds>31 || Valid(S)) return 0;
  S->Magic=0;S->Version=1;S->Armed=0;
  S->OriginalMode=Read(MTK_GUARD_BASE,Context);
  S->OriginalLength=Read(MTK_GUARD_BASE+4,Context);
  S->OriginalMarker=Read(MTK_GUARD_MARKER,Context)&15;S->Seconds=Seconds;
  Marker=Read(MTK_GUARD_MARKER,Context);
  Write(MTK_GUARD_MARKER,(Marker&~15U)|3U,Context);
  if ((Read(MTK_GUARD_MARKER,Context)&15)!=3) {
    Marker=Read(MTK_GUARD_MARKER,Context);
    Write(MTK_GUARD_MARKER,(Marker&~15U)|S->OriginalMarker,Context);return 0;
  }
  Write(MTK_GUARD_BASE+4,(Seconds<<11)|8U,Context);
  Write(MTK_GUARD_BASE+8,0x1971,Context);
  Mode=((S->OriginalMode&0x00ffffffU)&~CHANGED_BITS)|5U|MODE_KEY;
  Write(MTK_GUARD_BASE,Mode,Context);
  S->Magic=MTK_GUARD_MAGIC;S->Armed=1;
  if ((Read(MTK_GUARD_BASE,Context)&CHANGED_BITS)!=5U ||
      (Read(MTK_GUARD_BASE+4,Context)&0xffe0U)!=(Seconds<<11)) {
    MtkGuardDisarm(S,Read,Write,Context);return 0;
  }
  return 1;
}
int MtkGuardDisarm(MTK_GUARD_STATE *S,MTK_GUARD_READ Read,MTK_GUARD_WRITE Write,void *Context) {
  MTK_U32 Mode,Marker;
  if (!Valid(S) || !Read || !Write) return 0;
  Mode=Read(MTK_GUARD_BASE,Context)&0x00ffffffU;
  // The successful firmware path leaves the boot watchdog disabled.
  Mode=(Mode&~CHANGED_BITS)|(S->OriginalMode&(CHANGED_BITS&~1U))|MODE_KEY;
  Write(MTK_GUARD_BASE,Mode,Context);
  if ((Read(MTK_GUARD_BASE,Context)&CHANGED_BITS)!=(S->OriginalMode&(CHANGED_BITS&~1U))) return 0;
  Write(MTK_GUARD_BASE+4,(S->OriginalLength&0xffe0U)|8U,Context);
  Marker=Read(MTK_GUARD_MARKER,Context);
  Write(MTK_GUARD_MARKER,(Marker&~15U)|S->OriginalMarker,Context);
  if ((Read(MTK_GUARD_BASE+4,Context)&0xffe0U)!=(S->OriginalLength&0xffe0U) ||
      (Read(MTK_GUARD_MARKER,Context)&15)!=S->OriginalMarker) return 0;
  S->Armed=0;return 1;
}
void MtkGuardPet(const MTK_GUARD_STATE *S,MTK_GUARD_WRITE Write,void *Context) {
  if (Valid(S) && Write) Write(MTK_GUARD_BASE+8,0x1971,Context);
}
