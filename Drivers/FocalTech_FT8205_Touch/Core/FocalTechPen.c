/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechPen.h"
int FocalTechTouchDecodePen(const uint8_t *p,size_t n,FT8205_TOUCH_PEN_DATA *out){
 FT8205_TOUCH_PEN_DATA v={0};uint32_t x,y;
 if(!p || !out || n<15 || (p[1]>>4)!=0x0b)return 0;
 v.Tip=p[2]&1;v.Button1=(p[2]>>1)&1;v.Button2=(p[2]>>3)&1;
 v.Flag5=(p[2]>>5)&1;v.Tool=p[3]>>6;
 x=((uint32_t)(p[3]&15)<<12)|((uint32_t)p[4]<<4)|(p[5]>>4);
 y=((uint32_t)(p[5]&15)<<12)|((uint32_t)p[6]<<4)|(p[7]>>4);
 v.X=(x*5u)>>3;v.Y=(y*5u)>>3;
 v.Pressure=(uint16_t)(((uint16_t)(p[7]&15)<<8)|p[8]);
 v.TiltX=(int16_t)(((uint16_t)p[9]<<8)|p[10]);
 v.TiltY=(int16_t)(((uint16_t)p[11]<<8)|p[12]);
 v.Azimuth=(uint16_t)(((uint16_t)p[13]<<8)|p[14]);
 *out=v;return 1;
}
