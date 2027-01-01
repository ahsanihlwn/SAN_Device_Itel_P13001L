/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "RamDiskCheck.h"
#ifndef P13_RAMDISK_MAX_BYTES
#define P13_RAMDISK_MAX_BYTES 1073741824ULL
#endif
static MTK_U32 L32(const MTK_U8 *P) {return P[0]|((MTK_U32)P[1]<<8)|((MTK_U32)P[2]<<16)|((MTK_U32)P[3]<<24);}
static MTK_U64 L64(const MTK_U8 *P) {return L32(P)|((MTK_U64)L32(P+4)<<32);}
static int Same(const MTK_U8 *A,const MTK_U8 *B,MTK_U32 N) {while (N--) if (*A++!=*B++) return 0;return 1;}
static int Zero(const MTK_U8 *A,MTK_U32 N) {while (N--) if (*A++) return 0;return 1;}
static MTK_U32 Crc(const MTK_U8 *P,MTK_U32 N,int Header) {
  MTK_U32 C=~0U,I,B;for (I=0;I<N;++I) {C^=Header && I>=16 && I<20 ? 0 : P[I];for (B=0;B<8;++B) C=(C>>1)^(0xedb88320U&-(C&1U));}return ~C;
}
static int Fat(const MTK_U8 *P) {return P[510]==0x55 && P[511]==0xaa && P[11]==0 && P[12]==2;}
static int Header(const MTK_U8 *Image,MTK_U64 Sectors,MTK_U64 At,MTK_U64 Other,MTK_U64 *Array) {
  const MTK_U8 *H=Image+At*512;MTK_U32 Bytes=L32(H+12),Count=L32(H+80);
  static const MTK_U8 Magic[8]={'E','F','I',' ','P','A','R','T'};
  if (!Same(H,Magic,8) || L32(H+8)!=0x10000 || Bytes<92 || Bytes>512 ||
      L32(H+20) || L64(H+24)!=At || L64(H+32)!=Other || !Count || Count>128 ||
      L32(H+84)!=128 || Zero(H+56,16) || Crc(H,Bytes,1)!=L32(H+16)) return 0;
  *Array=L64(H+72);
  if (*Array>=Sectors || Count*128U>(Sectors-*Array)*512U) return 0;
  return Crc(Image+*Array*512,Count*128U,0)==L32(H+88);
}
int P13RamDiskCheck(const MTK_U8 *Image,MTK_U64 Size) {
  MTK_U64 Sectors,A,B,First,Last,Start,End,ArraySectors;MTK_U32 Count,I,Total;
  const MTK_U8 *H,*T,*E,*V;
  static const MTK_U8 Esp[16]={0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b};
  if (!Image || Size<65536 || Size>P13_RAMDISK_MAX_BYTES || Size%512) return 0;
  if (Fat(Image)) return 1;
  Sectors=Size/512;
  if (Image[510]!=0x55 || Image[511]!=0xaa || Image[450]!=0xee || L32(Image+454)!=1 ||
      L32(Image+458)!=Sectors-1 || !Zero(Image+462,48)) return 0;
  if (!Header(Image,Sectors,1,Sectors-1,&A) || !Header(Image,Sectors,Sectors-1,1,&B)) return 0;
  H=Image+512;T=Image+(Sectors-1)*512;Count=L32(H+80);First=L64(H+40);Last=L64(H+48);
  ArraySectors=((MTK_U64)Count*128+511)/512;
  if (A<2 || A+ArraySectors>First || First>Last || Last>=B || B+ArraySectors>Sectors-1 ||
      !Same(H+40,T+40,32) || Count!=L32(T+80) ||
      !Same(Image+A*512,Image+B*512,Count*128U)) return 0;
  E=Image+A*512;
  if (!Same(E,Esp,16) || Zero(E+16,16)) return 0;
  for (I=1;I<Count;++I) if (!Zero(E+I*128,128)) return 0;
  Start=L64(E+32);End=L64(E+40);
  if (Start<First || Start>End || End>Last) return 0;
  V=Image+Start*512;
  if (!Fat(V) || L32(V+28)!=Start) return 0;
  Total=V[19]|((MTK_U32)V[20]<<8);if (!Total) Total=L32(V+32);
  if ((MTK_U64)Total!=End-Start+1) return 0;
  return 2;
}
