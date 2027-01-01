/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_FOCALTECH_FRAME_H
#define P13001L_FOCALTECH_FRAME_H
#include "../FocalTechWireLib/FocalTechWire.h"

/* Stock FT8205P SPI path: command 0x01, 84-byte payload, 7-byte header,
 * two-byte CRC. Native transport has returned a CRC-valid recovery marker;
 * live finger reporting is not yet demonstrated.
 */
#define P13_TOUCH_SPI_FRAME_PAYLOAD 84u
#define P13_TOUCH_SPI_FRAME_TRANSFER (P13_TOUCH_SPI_FRAME_PAYLOAD + 9u)

/* Tx must have exactly 93 bytes. On failure it is untouched. */
P13_TOUCH_RESULT P13TouchBuildFrameRequest(uint8_t *Tx, size_t Length);

/* Rx must contain one complete 93-byte response; Out is unchanged on any
 * transport, CRC, recovery marker, pen, protocol or frame parsing error. Rx and Out must not
 * overlap. This does not perform SPI, retries, reset or firmware recovery.
 */
P13_TOUCH_RESULT P13TouchParseFrameResponse(const uint8_t *Rx, size_t Length,
                                           P13_TOUCH_FRAME *Out);
#endif
