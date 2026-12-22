/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "MtkSpiFifo.h"

int MtkSpiFifoPack(const uint8_t *bytes, size_t length,
                   uint32_t *words, size_t capacity, size_t *word_count) {
  uint32_t result[8] = {0}; size_t i, count;
  if (!bytes || !words || !word_count || !length || length > 32) return 0;
  count = (length + 3) / 4;
  if (capacity < count) return 0;
  for (i=0;i<length;i++) result[i/4] |= (uint32_t)bytes[i] << ((i%4)*8);
  for (i=0;i<count;i++) words[i]=result[i];
  *word_count=count;
  return 1;
}

int MtkSpiFifoUnpack(const uint32_t *words, size_t count,
                     uint8_t *bytes, size_t length) {
  size_t i;
  if (!words || !bytes || !length || length > 32 || count < (length+3)/4) return 0;
  for (i=0;i<length;i++) bytes[i]=(uint8_t)(words[i/4] >> ((i%4)*8));
  return 1;
}
