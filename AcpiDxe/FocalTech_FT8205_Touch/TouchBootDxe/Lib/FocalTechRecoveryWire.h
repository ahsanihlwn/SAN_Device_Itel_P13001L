/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_FOCALTECH_RECOVERY_WIRE_H
#define P13001L_FOCALTECH_RECOVERY_WIRE_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
 void *Context;
 int (*Exchange)(void *,const uint8_t *,uint8_t *,uint32_t);
 void (*StallUs)(void *,uint32_t);
 uint8_t *Tx,*Rx;
 size_t Capacity;
} P13_FTS_RECOVERY_WIRE;
/* These functions construct/validate packets and apply the stock 150 us
 * post-transfer delay. Caller owns watchdog, access guards, nonoverlapping
 * buffers and bus serialization. */
int P13FtsRecoveryWireRead(void *,uint8_t,uint8_t *,uint32_t);
int P13FtsRecoveryWireWrite(void *,uint8_t,const uint8_t *,uint32_t);
#endif
