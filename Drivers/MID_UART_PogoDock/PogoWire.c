/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Same framing as the supplied mid_uart_dock.ko and working EFI driver.
 * Windows owns layout, typematic and modifiers; do not translate to EFI keys.
 */
#include "PogoWire.h"
int MidPogoWireFeed(MID_POGO_WIRE *S, unsigned char B, unsigned long long Now,
                unsigned char Report[8]) {
  unsigned I,J;
  if (S->Count && Now-S->LastMs>30) S->Count=0;
  S->LastMs=Now;
  if (!S->Count && (!B || B>9)) return 0;
  S->Bytes[S->Count++]=B;
  if (S->Count!=(unsigned)S->Bytes[0]+1) return 0;
  S->Count=0;
  /* Stock tr_interrupt consumes ID 2's buttons and signed relative X/Y.
   * Require all five payload bytes; consume any trailing bytes in the frame.
   * R103 translates vendor wheel codes below.
   */
  if (S->Bytes[0]>=5 && S->Bytes[1]==2) {
    for (I=0;I<8;++I) Report[I]=0;
    Report[0]=S->Bytes[2]&7;
    Report[1]=S->Bytes[3];Report[2]=S->Bytes[4];
    /* Stock tr_interrupt (REA pogo-pointer-rea-001): with no buttons, code 1/9
     * is REL_WHEEL +1/-1 (0xFF also -1); with raw buttons==8, 9/1 is REL_HWHEEL
     * +1/-1. 0xEE reaches stock input_event as 255 and is left untranslated. */
    if (S->Bytes[0]>=5) {
      unsigned char Code=S->Bytes[5];
      if (S->Bytes[2]==0) {
        if (Code==1) Report[3]=1;
        else if (Code==9||Code==0xff) Report[3]=0xff;
      } else if (S->Bytes[2]==8) {
        if (Code==9) Report[4]=1;
        else if (Code==1) Report[4]=0xff;
      }
    }
    return 2;
  }
  if (S->Bytes[0]!=9 || S->Bytes[1]!=1 || S->Bytes[3]!=0) return 0;
  for (I=4;I<10;++I) {
    if ((S->Bytes[I]>=1 && S->Bytes[I]<=3) || S->Bytes[I]>0xe7) return 0;
    if (S->Bytes[I]) for (J=4;J<I;++J) if (S->Bytes[J]==S->Bytes[I]) return 0;
  }
  for (I=0;I<8;++I) Report[I]=S->Bytes[I+2];
  return 1;
}

