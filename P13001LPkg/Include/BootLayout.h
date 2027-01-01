/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Link addresses, not a snapshot of a device's RAM layout. The shim must prove
 * that this complete window is free in the current LK handoff before writing it.
 */
#ifndef P13001L_BOOT_LAYOUT_H
#define P13001L_BOOT_LAYOUT_H
#define P13001L_FD_BASE       0x52000000
#define P13001L_FD_SIZE       0x00700000
#define P13001L_INFO_BASE     0x52700000
#define P13001L_INFO_SIZE     0x00010000
#define P13001L_STACK_BASE    0x52710000
#define P13001L_STACK_SIZE    0x00040000
#define P13001L_VECTOR_BASE   0x52750000
#define P13001L_VECTOR_SIZE   0x00010000
#define P13001L_POOL_BASE     0x52800000
#define P13001L_POOL_SIZE     0x07800000
#define P13001L_WINDOW_SIZE   0x08000000
#define MT6789_FD_BASE        P13001L_FD_BASE
#define MT6789_WINDOW_SIZE    P13001L_WINDOW_SIZE
#endif
