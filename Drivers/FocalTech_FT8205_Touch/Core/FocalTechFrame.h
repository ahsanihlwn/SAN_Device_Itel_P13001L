/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_FOCALTECH_FRAME_H
#define FT8205_FOCALTECH_FRAME_H
#include "FocalTechWire.h"

/* Stock FT8205P SPI path: command 0x01, 84-byte payload, 7-byte header,
 * two-byte CRC. Native transport has returned a CRC-valid recovery marker;
 * live finger reporting is not yet demonstrated.
 */
#define FT8205_TOUCH_SPI_FRAME_PAYLOAD 84u
#define FT8205_TOUCH_SPI_FRAME_TRANSFER (FT8205_TOUCH_SPI_FRAME_PAYLOAD + 9u)

/* Tx must have exactly 93 bytes. On failure it is untouched. */
FT8205_TOUCH_RESULT FocalTechTouchBuildFrameRequest(uint8_t *Tx, size_t Length);

/* Rx must contain one complete 93-byte response; Out is unchanged on any
 * transport, CRC, recovery marker, pen, protocol or frame parsing error. Rx and Out must not
 * overlap. This does not perform SPI, retries, reset or firmware recovery.
 */
FT8205_TOUCH_RESULT FocalTechTouchParseFrameResponse(const uint8_t *Rx, size_t Length,
                                           FT8205_TOUCH_FRAME *Out);
#endif
