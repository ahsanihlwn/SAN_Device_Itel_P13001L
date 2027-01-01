/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechFrame.h"

P13_TOUCH_RESULT P13TouchBuildFrameRequest(uint8_t *Tx, size_t Length)
{
  size_t I;
  if (Tx == NULL) return P13_TOUCH_ARGUMENT;
  if (Length != P13_TOUCH_SPI_FRAME_TRANSFER) return P13_TOUCH_TRUNCATED;
  for (I = 0; I < Length; ++I) Tx[I] = 0;
  Tx[0] = 1;
  Tx[1] = 0xa0;
  Tx[2] = 0;
  Tx[3] = P13_TOUCH_SPI_FRAME_PAYLOAD;
  return P13_TOUCH_OK;
}

P13_TOUCH_RESULT P13TouchParseFrameResponse(const uint8_t *Rx, size_t Length,
                                           P13_TOUCH_FRAME *Out)
{
  const uint8_t *Payload;
  P13_TOUCH_RESULT Result;
  if (Rx == NULL || Out == NULL) return P13_TOUCH_ARGUMENT;
  if (Length != P13_TOUCH_SPI_FRAME_TRANSFER) return P13_TOUCH_TRUNCATED;
  Result = P13TouchSpiReadPayload(Rx, Length, P13_TOUCH_SPI_FRAME_PAYLOAD, &Payload);
  if (Result != P13_TOUCH_OK) return Result;
  /* The stock SPI IRQ handler recognizes EF at payload positions 1..3 as
   * firmware-recovery indication, and never parses it as finger input. */
  if (Payload[1] == 0xef && Payload[2] == 0xef && Payload[3] == 0xef)
    return P13_TOUCH_RECOVERY;
  return P13TouchDecode(Payload, P13_TOUCH_SPI_FRAME_PAYLOAD,
                        P13_TOUCH_MAX_CONTACTS, Out);
}
