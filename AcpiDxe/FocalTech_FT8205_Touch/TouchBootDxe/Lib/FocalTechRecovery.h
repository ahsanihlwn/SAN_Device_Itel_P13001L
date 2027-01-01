/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_FOCALTECH_RECOVERY_H
#define P13001L_FOCALTECH_RECOVERY_H
#include "FocalTechFw.h"
/* Offline-testable sequence only. Callbacks must implement stock SPI framing,
 * status/CRC checking and ownership guards. Firmware identity and hash must
 * be verified by the caller. No retry or controller reset is performed here.
 * OK means the start command was accepted; it does not prove running firmware. */
typedef struct {
 void *Context;
 int (*Read)(void *,uint8_t,uint8_t *,uint32_t);
 int (*Write)(void *,uint8_t,const uint8_t *,uint32_t);
 void (*StallUs)(void *,uint32_t);
} P13_FTS_RECOVERY_IO;
typedef enum {
 P13_FTS_RECOVERY_OK=0,P13_FTS_RECOVERY_ARGUMENT,P13_FTS_RECOVERY_ID,
 P13_FTS_RECOVERY_GATE,P13_FTS_RECOVERY_TRANSFER,P13_FTS_RECOVERY_ECC_TIMEOUT,
 P13_FTS_RECOVERY_ECC_MISMATCH
} P13_FTS_RECOVERY_RESULT;
P13_FTS_RECOVERY_RESULT P13FtsRecover(const P13_FTS_RECOVERY_IO *,const uint8_t *,size_t);
#endif
