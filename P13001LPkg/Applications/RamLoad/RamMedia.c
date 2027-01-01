/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "RamMedia.h"
#include "RamDiskCheck.h"
static MTK_U32 L32(const MTK_U8 *P) {return P[0]|((MTK_U32)P[1]<<8)|((MTK_U32)P[2]<<16)|((MTK_U32)P[3]<<24);}
static MTK_U64 L64(const MTK_U8 *P) {return L32(P)|((MTK_U64)L32(P+4)<<32);}
static void W32(MTK_U8 *P,MTK_U32 V) {unsigned I;for(I=0;I<4;++I) P[I]=(MTK_U8)(V>>(I*8));}
static void W64(MTK_U8 *P,MTK_U64 V) {W32(P,(MTK_U32)V);W32(P+4,(MTK_U32)(V>>32));}
int P13UpperCandidate(MTK_U64 Start,MTK_U64 Pages,MTK_U64 Bytes,MTK_U64 *Base) {
  MTK_U64 End;
  if(!Base || (Start&4095) || !Pages || Pages>((~0ULL)-Start)/4096 ||
     !Bytes || (Bytes&4095) || Bytes>0x140000000ULL) return 0;
  End=Start+Pages*4096;
  if(Start<0x100000000ULL) Start=0x100000000ULL;
  if(End>0x240000000ULL) End=0x240000000ULL;
  if(End<=Start || Bytes>End-Start) return 0;
  *Base=End-Bytes;return 1;
}
int P13BuildRamMediaTable(const MTK_U8 *Image,MTK_U64 Bytes,MTK_U64 Base,
                         MTK_U32 ImageCrc,MTK_U8 Table[P13_RAM_MEDIA_TABLE_BYTES]) {
  int Kind;MTK_U64 Offset=0,Volume=Bytes;MTK_U32 I,Total;MTK_U8 Sum=0;
  static const char Header[]="P13R";static const char Oem[]="P130  RAMMEDIA";
  if(!Table || Base<0x100000000ULL || (Base&4095) ||
     Base>=0x240000000ULL || Bytes>0x240000000ULL-Base ||
     Bytes>0x140000000ULL || !(Kind=P13RamDiskCheck(Image,Bytes))) return 0;
  if(Kind==2) {
    const MTK_U8 *E=Image+L64(Image+512+72)*512;
    Offset=L64(E+32)*512;Volume=(L64(E+40)-L64(E+32)+1)*512;
  }
  Total=Image[Offset+19]|((MTK_U32)Image[Offset+20]<<8);
  if(!Total) Total=L32(Image+Offset+32);
  if((MTK_U64)Total*512!=Volume) return 0;
  for(I=0;I<P13_RAM_MEDIA_TABLE_BYTES;++I) Table[I]=0;
  for(I=0;I<4;++I) Table[I]=(MTK_U8)Header[I];
  W32(Table+4,P13_RAM_MEDIA_TABLE_BYTES);Table[8]=1;
  for(I=0;I<14;++I) Table[10+I]=(MTK_U8)Oem[I];
  W32(Table+24,1);W32(Table+28,0x50333150);W32(Table+32,1);
  W32(Table+36,1);W32(Table+40,1);W64(Table+44,Base);W64(Table+52,Bytes);
  W64(Table+60,Offset);W64(Table+68,Volume);W32(Table+76,512);W32(Table+80,ImageCrc);
  for(I=0;I<P13_RAM_MEDIA_TABLE_BYTES;++I) Sum=(MTK_U8)(Sum+Table[I]);
  Table[9]=(MTK_U8)(0-Sum);return 1;
}
