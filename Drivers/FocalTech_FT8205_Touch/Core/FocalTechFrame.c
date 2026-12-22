/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechFrame.h"

FT8205_TOUCH_RESULT FocalTechTouchBuildFrameRequest(uint8_t *Tx, size_t Length)
{
  size_t I;
  if (Tx == NULL) return FT8205_TOUCH_ARGUMENT;
  if (Length != FT8205_TOUCH_SPI_FRAME_TRANSFER) return FT8205_TOUCH_TRUNCATED;
  for (I = 0; I < Length; ++I) Tx[I] = 0;
  Tx[0] = 1;
  Tx[1] = 0xa0;
  Tx[2] = 0;
  Tx[3] = FT8205_TOUCH_SPI_FRAME_PAYLOAD;
  return FT8205_TOUCH_OK;
}

FT8205_TOUCH_RESULT FocalTechTouchParseFrameResponse(const uint8_t *Rx, size_t Length,
                                           FT8205_TOUCH_FRAME *Out)
{
  const uint8_t *Payload;
  FT8205_TOUCH_RESULT Result;
  if (Rx == NULL || Out == NULL) return FT8205_TOUCH_ARGUMENT;
  if (Length != FT8205_TOUCH_SPI_FRAME_TRANSFER) return FT8205_TOUCH_TRUNCATED;
  Result = FocalTechTouchSpiReadPayload(Rx, Length, FT8205_TOUCH_SPI_FRAME_PAYLOAD, &Payload);
  if (Result != FT8205_TOUCH_OK) return Result;
  /* The stock SPI IRQ handler recognizes EF at payload positions 1..3 as
   * firmware-recovery indication, and never parses it as finger input. */
  if (Payload[1] == 0xef && Payload[2] == 0xef && Payload[3] == 0xef)
    return FT8205_TOUCH_RECOVERY;
  return FocalTechTouchDecode(Payload, FT8205_TOUCH_SPI_FRAME_PAYLOAD,
                        FT8205_TOUCH_MAX_CONTACTS, Out);
}
