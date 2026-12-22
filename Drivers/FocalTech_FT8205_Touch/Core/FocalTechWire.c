/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechWire.h"

static uint16_t
Crc16(const uint8_t *Bytes, size_t Length)
{
  uint16_t Crc = 0xffffu;
  size_t I;
  unsigned Bit;

  for (I = 0; I < Length; ++I) {
    Crc ^= Bytes[I];
    for (Bit = 0; Bit < 8; ++Bit) {
      Crc = (uint16_t)((Crc >> 1) ^ ((Crc & 1u) ? 0x8408u : 0u));
    }
  }
  return Crc;
}

FT8205_TOUCH_RESULT
FocalTechTouchSpiReadPayload(const uint8_t *Rx, size_t Length, size_t PayloadLength,
                      const uint8_t **Payload)
{
  uint16_t Expected;

  if (Rx == NULL || Payload == NULL || PayloadLength == 0 ||
      PayloadLength > 65535u) {
    return FT8205_TOUCH_ARGUMENT;
  }
  /* PayloadLength is bounded before this addition, including on 32-bit hosts. */
  if (Length < PayloadLength + 9u) {
    return FT8205_TOUCH_TRUNCATED;
  }
  if ((Rx[3] & 0xa0u) != 0) {
    return FT8205_TOUCH_SPI_STATUS;
  }
  Expected = (uint16_t)((uint16_t)Rx[7u + PayloadLength] |
                       ((uint16_t)Rx[8u + PayloadLength] << 8));
  if (Crc16(Rx + 7u, PayloadLength) != Expected) {
    return FT8205_TOUCH_SPI_CRC;
  }
  *Payload = Rx + 7u;
  return FT8205_TOUCH_OK;
}

FT8205_TOUCH_RESULT
FocalTechTouchDecode(const uint8_t *Buffer, size_t Length, uint8_t MaxContacts,
               FT8205_TOUCH_FRAME *Out)
{
  FT8205_TOUCH_FRAME Frame = {0};
  FT8205_TOUCH_CONTACT *Contact;
  size_t Start, Stride, Record, Limit;
  uint16_t Mask;
  uint8_t Id, Event;
  int Active;

  if (Buffer == NULL || Out == NULL || MaxContacts == 0 ||
      MaxContacts > FT8205_TOUCH_MAX_CONTACTS) {
    return FT8205_TOUCH_ARGUMENT;
  }
  if (Length < 2u) {
    return FT8205_TOUCH_TRUNCATED;
  }
  Frame.Protocol = Buffer[1] >> 4;
  Frame.HeaderCount = Buffer[1] & 0x0fu;
  if (Frame.Protocol == 0x0bu) {
    return FT8205_TOUCH_PEN;
  }
  if (Frame.Protocol != 0 && Frame.Protocol != 2) {
    return FT8205_TOUCH_UNSUPPORTED;
  }
  if (Frame.HeaderCount > MaxContacts ||
      (Frame.Protocol == 2 && Frame.HeaderCount == 0)) {
    return FT8205_TOUCH_COUNT;
  }
  Start = Frame.Protocol == 0 ? 2u : 4u;
  Stride = Frame.Protocol == 0 ? 6u : 8u;
  Limit = Frame.Protocol == 0 ? MaxContacts : Frame.HeaderCount;

  for (Record = 0; Record < Limit; ++Record, Start += Stride) {
    /* Read the sentinel/ID only after proving its byte is present. Legacy
     * frames terminate at a slot whose ID nibble is >= 10, as in stock.
     */
    if (Length < Start + 3u) {
      return FT8205_TOUCH_TRUNCATED;
    }
    Id = Buffer[Start + 2u] >> 4;
    if (Frame.Protocol == 0 && Id >= FT8205_TOUCH_MAX_CONTACTS) {
      break;
    }
    if (Length < Start + Stride) {
      return FT8205_TOUCH_TRUNCATED;
    }
    if (Id >= MaxContacts) {
      return FT8205_TOUCH_ID;
    }
    Mask = (uint16_t)(1u << Id);
    if ((Frame.SeenMask & Mask) != 0) {
      return FT8205_TOUCH_DUPLICATE;
    }
    Event = Buffer[Start] >> 6;
    /* Stock treats reserved event 3 as inactive. Reject it conservatively
     * until native traces establish whether this controller emits it.
     */
    if (Event == 3u) {
      return FT8205_TOUCH_EVENT;
    }
    Active = Event == 0 || Event == 2;
    if (Frame.Protocol == 0 && Active && Frame.HeaderCount == 0) {
      return FT8205_TOUCH_COUNT;
    }
    Contact = &Frame.Contacts[Frame.Count];
    Contact->Id = Id;
    Contact->Event = Event;
    Contact->X = (uint16_t)(((uint16_t)(Buffer[Start] & 0x0fu) << 8) |
                            Buffer[Start + 1u]);
    Contact->Y = (uint16_t)(((uint16_t)(Buffer[Start + 2u] & 0x0fu) << 8) |
                            Buffer[Start + 3u]);
    if (Frame.Protocol == 0) {
      Contact->Pressure = Buffer[Start + 4u] ? Buffer[Start + 4u] : 0x3fu;
      Contact->Major = Buffer[Start + 5u] ? Buffer[Start + 5u] : 9u;
      Contact->Minor = Contact->Major;
    } else {
      /* The shipped PV2 parser ultimately keeps coarse 12-bit X/Y. */
      Contact->Pressure = 0x3fu;
      Contact->Major = Buffer[Start + 5u] ? Buffer[Start + 5u] : 9u;
      Contact->Minor = Buffer[Start + 6u] ? Buffer[Start + 6u] : 9u;
    }
    Frame.SeenMask |= Mask;
    if (Active) {
      Frame.ActiveMask |= Mask;
    }
    ++Frame.Count;
  }
  /* The shipped legacy path rejects a frame with no records. This is not a
   * release-all report; release synthesis belongs in the stateful adapter.
   */
  if (Frame.Count == 0) {
    return FT8205_TOUCH_COUNT;
  }
  *Out = Frame;
  return FT8205_TOUCH_OK;
}
