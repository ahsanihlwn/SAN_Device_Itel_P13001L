/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "TouchHidFrame.h"
#include <stddef.h>
static int Valid(const FT8205_TOUCH_STATE *s,uint16_t x,uint16_t y) {
 unsigned i; if (!s || (s->ActiveMask & ~0x3ffU)) return 0;
 for (i=0;i<FT8205_TOUCH_MAX_CONTACTS;++i) if (s->ActiveMask & (1U<<i)) {
  const FT8205_TOUCH_CONTACT *c=&s->Last[i];
  if(c->Id!=i || c->X>x || c->Y>y || c->Event==1 || c->Event>2) return 0;
 }
 return 1;
}
static void Encode(uint8_t *r,const FT8205_TOUCH_STATE *before,const FT8205_TOUCH_STATE *after,int release) {
 unsigned i,n=0;uint16_t mask=release?before->ActiveMask:after->ActiveMask;
 r[0]=1;
 for(i=0;i<FT8205_TOUCH_MAX_CONTACTS;++i) if(mask & (1U<<i)) {
  int active=(after->ActiveMask & (1U<<i))!=0;
  const FT8205_TOUCH_CONTACT *c=active?&after->Last[i]:&before->Last[i];
  uint8_t *slot=r+1+n*6;
  slot[0]=(uint8_t)active;slot[1]=(uint8_t)i;
  slot[2]=(uint8_t)c->X;slot[3]=(uint8_t)(c->X>>8);
  slot[4]=(uint8_t)c->Y;slot[5]=(uint8_t)(c->Y>>8);++n;
 }
 r[FT8205_HID_REPORT_BYTES-1]=(uint8_t)n;
}
int FocalTechTouchHidPrepare(const FT8205_TOUCH_STATE *before,const FT8205_TOUCH_STATE *after,
                       uint16_t maxx,uint16_t maxy,FT8205_HID_FRAMES *out) {
 FT8205_HID_FRAMES next={0};uint16_t departed,arrived;
 if (!out || !maxx || !maxy || !Valid(before,maxx,maxy) || !Valid(after,maxx,maxy)) return 0;
 departed=(uint16_t)(before->ActiveMask & ~after->ActiveMask);
 arrived=(uint16_t)(after->ActiveMask & ~before->ActiveMask);
 next.Count=1;Encode(next.Report[0],before,after,departed!=0);
 if(departed && arrived) {next.Count=2;Encode(next.Report[1],before,after,0);}
 *out=next;return 1;
}
