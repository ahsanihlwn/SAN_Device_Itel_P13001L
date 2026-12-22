/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "TouchPenHid.h"
#include "Core/FocalTechPen.h"
int FocalTechPenHidRelease(const FT8205_PEN_STATE *before,FT8205_PEN_PREPARED *out){
 FT8205_PEN_PREPARED p={0};
 if(!before || !out || before->InContact>1 || before->Barrel>1 || before->Pressure>4095)return 0;
 p.Next=*before;
 if(before->InContact){
  p.Emit=1;p.Next.InContact=0;p.Next.Barrel=0;p.Next.Pressure=0;p.Report[0]=3;
  p.Report[2]=(uint8_t)p.Next.X;p.Report[3]=(uint8_t)(p.Next.X>>8);
  p.Report[4]=(uint8_t)p.Next.Y;p.Report[5]=(uint8_t)(p.Next.Y>>8);
 }
 *out=p;return 1;
}
int FocalTechPenHidPrepare(const FT8205_PEN_STATE *before,const uint8_t *payload,size_t length,
 uint16_t max_x,uint16_t max_y,FT8205_PEN_PREPARED *out){
 FT8205_PEN_PREPARED p={0};FT8205_TOUCH_PEN_DATA pen;uint8_t flags;
 if(!before || !out || !max_x || !max_y || !FocalTechTouchDecodePen(payload,length,&pen))return 0;
 if(before->InContact>1 || before->Barrel>1 || before->X>max_x || before->Y>max_y || before->Pressure>4095)return 0;
 p.Next=*before;
 if(pen.Tip && pen.Pressure){
  if(pen.X>max_x || pen.Y>max_y)return 0;
  p.Next.X=(uint16_t)pen.X;p.Next.Y=(uint16_t)pen.Y;p.Next.Pressure=pen.Pressure;
  p.Next.InContact=1;p.Next.Barrel=pen.Button1;p.Emit=1;
 } else if(before->InContact){
  p.Next.InContact=0;p.Next.Barrel=0;p.Next.Pressure=0;p.Emit=1;
 }
 if(p.Emit){
  flags=(uint8_t)(p.Next.InContact?(3u | (p.Next.Barrel?4u:0u)):0u);
  p.Report[0]=3;p.Report[1]=flags;p.Report[2]=(uint8_t)p.Next.X;p.Report[3]=(uint8_t)(p.Next.X>>8);
  p.Report[4]=(uint8_t)p.Next.Y;p.Report[5]=(uint8_t)(p.Next.Y>>8);
  p.Report[6]=(uint8_t)p.Next.Pressure;p.Report[7]=(uint8_t)(p.Next.Pressure>>8);
 }
 *out=p;return 1;
}
