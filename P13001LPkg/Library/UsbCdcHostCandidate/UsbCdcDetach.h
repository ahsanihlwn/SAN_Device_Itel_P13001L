/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_USB_CDC_DETACH_H
#define P13001L_USB_CDC_DETACH_H
#ifdef MTK_BOOTINFO_EDK2
#include <libfdt_env.h>
#else
#include <stdint.h>
#endif
typedef struct {
 void *context;
 int (*valid)(void *); /* Exclusive paused CDC, stable clocks, not stopped. */
 uint8_t (*read8)(void *,uint16_t);
 uint16_t (*read16)(void *,uint16_t);
 uint32_t (*read32)(void *,uint16_t);
 void (*write8)(void *,uint16_t,uint8_t);
 void (*write16)(void *,uint16_t,uint16_t);
 void (*write32)(void *,uint16_t,uint32_t);
 void (*barrier)(void *);
} P13_CDC_DETACH_IO;
/* Disconnect device pull-up and mask bridge interrupts. A failed operation
 * can be partial: leave CDC paused and quarantine; never blindly resume. */
int P13CdcDetachDevice(const P13_CDC_DETACH_IO *);
#endif
