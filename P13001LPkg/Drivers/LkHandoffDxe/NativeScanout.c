/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * For BGRX, the reserved byte must not become pixel alpha. MediaTek's pinned
 * DRM OVL driver sets alpha_con=0 for XRGB/XBGR/RGBX/BGRX with opaque alpha.
 * Reidentify the active LK layer; change only AEN and its constant alpha byte.
 */
#include "NativeScanout.h"
int MtkOpaqueScanout(const MTK_BOOT_INFO *Info,P13001L_SCAN_READ Read,
                     P13001L_SCAN_WRITE Write,void *Context) {
  MTK_U64 Controller,Layer;
  MTK_U32 Index,Enabled,Roi,Con,Size,Pitch,Buffer,Value;
  int L,Layers;
  if (!Info || !Read || !Write || !Info->DisplayReady || Info->PixelFormat!=MTK_PIXEL_BGRX ||
      !Info->Width || !Info->Height || Info->Stride!=Info->Width*4 ||
      Info->FrameBuffer>0xffffffffULL) return 0;
  for (Index=0; Index<2; ++Index) {
    Controller=Index==0 ? 0x14005000 : 0x14006000;Layers=Index==0 ? 4 : 2;
    if (!(Read(Controller+0xc,Context)&1)) continue;
    Enabled=Read(Controller+0x2c,Context);Roi=Read(Controller+0x20,Context);
    if ((Roi&0xfff)!=Info->Width || ((Roi>>16)&0xfff)!=Info->Height) continue;
    for (L=Layers-1; L>=0; --L) {
      if (!(Enabled&(1U<<L))) continue;
      Layer=Controller+(MTK_U32)L*0x20;
      Con=Read(Layer+0x30,Context);Size=Read(Layer+0x38,Context);
      Pitch=Read(Layer+0x44,Context);Buffer=Read(Layer+0xf40,Context);
      if (((Con>>12)&15)!=2 || (Con&0x01000600) || ((Con>>28)&3) ||
          Read(Layer+0x3c,Context) || (Size&0xffff)!=Info->Width || (Size>>16)!=Info->Height ||
          (Pitch&0xffff)!=Info->Stride || Buffer!=Info->FrameBuffer) continue;
      if (Read(Layer+0x30,Context)!=Con || Read(Layer+0xf40,Context)!=Buffer ||
          Read(Layer+0x38,Context)!=Size || Read(Layer+0x44,Context)!=Pitch ||
          Read(Controller+0x2c,Context)!=Enabled) continue;
      Value=(Con&~0x1ffU)|0xff;
      if (Value!=Con) Write(Layer+0x30,Value,Context);
      return Read(Layer+0x30,Context)==Value;
    }
  }
  return 0;
}
