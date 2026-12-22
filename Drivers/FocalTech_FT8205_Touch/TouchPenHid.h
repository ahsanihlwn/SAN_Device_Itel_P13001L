/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_TOUCH_PEN_HID_H
#define FT8205_TOUCH_PEN_HID_H
#include <stddef.h>
#include <stdint.h>
#define FT8205_PEN_REPORT_BYTES 8u
typedef struct {uint16_t X,Y,Pressure;uint8_t InContact,Barrel;} FT8205_PEN_STATE;
typedef struct {FT8205_PEN_STATE Next;uint8_t Emit;uint8_t Report[FT8205_PEN_REPORT_BYTES];} FT8205_PEN_PREPARED;
/* Pure experimental mapping of stock protocol-B packets. It reports contact
 * only, not hover or eraser. Caller verifies complete transfer and CRC. */
int FocalTechPenHidPrepare(const FT8205_PEN_STATE *before,const uint8_t *payload,size_t length,
                     uint16_t max_x,uint16_t max_y,FT8205_PEN_PREPARED *out);
int FocalTechPenHidRelease(const FT8205_PEN_STATE *before,FT8205_PEN_PREPARED *out);
#endif
