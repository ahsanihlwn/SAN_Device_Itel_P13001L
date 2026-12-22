/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "TouchHidDescriptor.h"
typedef struct {uint8_t Bytes[FT8205_TOUCH_HID_DESCRIPTOR_MAX];size_t Used;} BUILDER;
static void Byte(BUILDER *b,uint8_t x){b->Bytes[b->Used++]=x;}
static void Item(BUILDER *b,uint8_t tag,uint8_t value){Byte(b,tag);Byte(b,value);}
static void Item16(BUILDER *b,uint8_t tag,uint16_t value){Byte(b,tag);Byte(b,(uint8_t)value);Byte(b,(uint8_t)(value>>8));}
static void Axis(BUILDER *b,uint8_t usage,uint16_t logical,uint16_t physical){
 Item(b,0x05,0x01);Item(b,0x09,usage);Item(b,0x15,0);Item16(b,0x26,logical);
 Item(b,0x35,0);Item16(b,0x46,physical);Item(b,0x55,0x0e); /* exponent -2 */
 Item(b,0x65,0x11); /* SI linear, centimeters */
 Item(b,0x75,16);Item(b,0x95,1);Item(b,0x81,0x02);
 Item(b,0x55,0);Item(b,0x65,0);Item(b,0x35,0);Item(b,0x45,0);
}
int FocalTechTouchHidDescriptor(uint16_t x,uint16_t y,uint16_t px,uint16_t py,
 uint8_t *out,size_t cap,size_t *written){
 BUILDER b={{0},0};unsigned i;size_t n;
 if(!x || !y || x>6552u || y>6552u || !px || !py || !out || !written)return 0;
 Item(&b,0x05,0x0d);Item(&b,0x09,0x04);Item(&b,0xa1,0x01);Item(&b,0x85,1);
 for(i=0;i<10;i++){
  Item(&b,0x05,0x0d);Item(&b,0x09,0x22);Item(&b,0xa1,0x02);
  Item(&b,0x09,0x42);Item(&b,0x15,0);Item(&b,0x25,1);
  Item(&b,0x75,1);Item(&b,0x95,1);Item(&b,0x81,0x02);
  Item(&b,0x75,7);Item(&b,0x95,1);Item(&b,0x81,0x03);
  Item(&b,0x09,0x51);Item(&b,0x15,0);Item(&b,0x25,9);
  Item(&b,0x75,8);Item(&b,0x95,1);Item(&b,0x81,0x02);
  Axis(&b,0x30,x,px);Axis(&b,0x31,y,py);Byte(&b,0xc0);
 }
 Item(&b,0x05,0x0d);Item(&b,0x09,0x54);Item(&b,0x15,0);Item(&b,0x25,10);
 Item(&b,0x75,8);Item(&b,0x95,1);Item(&b,0x81,0x02);
 Item(&b,0x85,2);Item(&b,0x09,0x55);Item(&b,0x15,0);Item(&b,0x25,10);
 Item(&b,0x75,8);Item(&b,0x95,1);Item(&b,0xb1,0x02);Byte(&b,0xc0);
 /* Separate pen top-level collection; contact-only, no hover or eraser. */
 Item(&b,0x05,0x0d);Item(&b,0x09,0x02);Item(&b,0xa1,0x01);Item(&b,0x85,3);
 Item(&b,0x09,0x20);Item(&b,0xa1,0x00); /* Stylus, physical collection */
 Item(&b,0x09,0x42);Item(&b,0x09,0x32);Item(&b,0x09,0x44);
 Item(&b,0x15,0);Item(&b,0x25,1);Item(&b,0x75,1);Item(&b,0x95,3);Item(&b,0x81,0x02);
 Item(&b,0x75,5);Item(&b,0x95,1);Item(&b,0x81,0x03);
 Axis(&b,0x30,(uint16_t)(x*10u+9u),px);Axis(&b,0x31,(uint16_t)(y*10u+9u),py);
 Item(&b,0x05,0x0d);Item(&b,0x09,0x30);Item(&b,0x15,0);Item16(&b,0x26,4095);
 Item(&b,0x75,16);Item(&b,0x95,1);Item(&b,0x81,0x02);Byte(&b,0xc0);Byte(&b,0xc0);
 n=b.Used;if(n>cap)return 0;for(i=0;i<n;i++)out[i]=b.Bytes[i];*written=n;return 1;
}
