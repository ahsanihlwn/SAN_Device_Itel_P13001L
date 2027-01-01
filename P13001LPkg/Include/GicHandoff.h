/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_GIC_HANDOFF_H
#define P13001L_GIC_HANDOFF_H
// Private boot-services diagnostic table. Not an OS or runtime interface.
#define P13001L_GIC_HANDOFF_GUID \
  {0xe199fe42,0x481e,0x4f89,{0xa4,0xf7,0xa9,0x26,0xdb,0x19,0xc0,0xfa}}
typedef struct {
  UINT32 Version;
  UINT32 Size;
  UINT64 ControlBefore, ControlAfter;
  UINT32 ActiveBefore, ActiveAfter, PendingBefore, PendingAfter;
} P13001L_GIC_HANDOFF;
#endif
