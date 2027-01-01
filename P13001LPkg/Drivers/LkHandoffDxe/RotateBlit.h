/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_ROTATE_BLIT_H
#define P13001L_ROTATE_BLIT_H
#include "BootInfo.h"
/* Logical landscape surface is Height x Width. Present clockwise into LK VRAM. */
int MtkPresentLandscape(const MTK_BOOT_INFO *Info, const MTK_U32 *Surface,
                        MTK_U64 SurfacePixels, MTK_U32 X, MTK_U32 Y,
                        MTK_U32 Width, MTK_U32 Height);
int MtkSurfaceMove(MTK_U32 *Surface, MTK_U64 Pixels,
                   MTK_U32 SurfaceWidth, MTK_U32 SurfaceHeight, MTK_U32 Pitch,
                   MTK_U32 SourceX, MTK_U32 SourceY, MTK_U32 DestX, MTK_U32 DestY,
                   MTK_U32 Width, MTK_U32 Height);
#endif
