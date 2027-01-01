/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13_MEDIA_HANDOFF_H
#define P13_MEDIA_HANDOFF_H
#include <Uefi.h>
EFI_STATUS P13MediaPreflight(VOID);
EFI_STATUS P13MediaAllocate(UINTN Pages,EFI_PHYSICAL_ADDRESS *Memory);
EFI_STATUS P13MediaPublish(CONST UINT8 *Image,UINT64 Bytes,UINT64 Base,UINT32 Crc);
#endif
