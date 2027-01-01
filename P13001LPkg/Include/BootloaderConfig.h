/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_BOOTLOADER_CONFIG_H
#define P13001L_BOOTLOADER_CONFIG_H
typedef struct {
  UINTN Address;
  UINT32 Mask;
  UINT32 Value;
} P13001L_BOOTLOADER_CONFIG;
EFI_STATUS ReadBootloaderConfig(CONST VOID *Fdt, UINT32 Size, P13001L_BOOTLOADER_CONFIG *Config);
STATIC inline UINT32 BootloaderMarker(UINT32 Original, CONST P13001L_BOOTLOADER_CONFIG *Config) {
  return (Original & ~Config->Mask) | (Config->Value & Config->Mask);
}
#endif
