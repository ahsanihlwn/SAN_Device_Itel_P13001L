/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef FT8205_FOCALTECH_WIRE_H
#define FT8205_FOCALTECH_WIRE_H

#include <stddef.h>
#include <stdint.h>

/* Pure packet handling: no allocation, hardware access, timing or OS APIs.
 * Layouts derive from the shipped FT8205P module; see the R74 porting notes.
 * No coordinate rotation/calibration or HID descriptor is implied here.
 */
#define FT8205_TOUCH_MAX_CONTACTS 10u

typedef enum {
  FT8205_TOUCH_OK = 0,
  FT8205_TOUCH_ARGUMENT,
  FT8205_TOUCH_TRUNCATED,
  FT8205_TOUCH_UNSUPPORTED,
  FT8205_TOUCH_PEN,
  FT8205_TOUCH_COUNT,
  FT8205_TOUCH_ID,
  FT8205_TOUCH_DUPLICATE,
  FT8205_TOUCH_EVENT,
  FT8205_TOUCH_SPI_STATUS,
  FT8205_TOUCH_SPI_CRC,
  FT8205_TOUCH_RECOVERY       /* stock SPI firmware-recovery marker */
} FT8205_TOUCH_RESULT;

typedef struct {
  uint16_t X;
  uint16_t Y;
  uint8_t Id;
  uint8_t Event;       /* 0: down, 1: up, 2: contact; 3 is rejected. */
  uint8_t Pressure;
  uint8_t Major;
  uint8_t Minor;
} FT8205_TOUCH_CONTACT;

typedef struct {
  FT8205_TOUCH_CONTACT Contacts[FT8205_TOUCH_MAX_CONTACTS];
  uint16_t SeenMask;
  uint16_t ActiveMask;
  uint8_t Protocol;    /* 0: legacy, 2: PV2 */
  uint8_t HeaderCount;
  uint8_t Count;       /* Includes explicit up records. */
} FT8205_TOUCH_FRAME;

/* Returns raw 12-bit coordinates, preserving records in wire order. Header
 * count is not assumed to equal the number of records in a legacy frame.
 * On failure, Out is unchanged. Callers must not manufacture a release or
 * overwrite previous input state from an invalid/unknown/pen frame.
 * Buffer and Out must not overlap; MaxContacts must be in [1, 10].
 */
FT8205_TOUCH_RESULT
FocalTechTouchDecode(const uint8_t *Buffer, size_t Length, uint8_t MaxContacts,
               FT8205_TOUCH_FRAME *Out);

/* Validate the response to a stock-format SPI read. Payload begins at byte 7,
 * followed by its little-endian CRC16 (init ffff, reflected polynomial 8408,
 * no final XOR). Length is the available RX byte count, not a DMA allocation
 * size. PayloadLength must be in [1, 65535]. Output is unchanged on failure.
 * The returned view lives as long as the caller's RX buffer.
 */
FT8205_TOUCH_RESULT
FocalTechTouchSpiReadPayload(const uint8_t *Rx, size_t Length, size_t PayloadLength,
                      const uint8_t **Payload);

#endif
