/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Shared SMCCC + TCG CRB ABI contract for P13001L Path C2 S-EL1 fTPM 2.0.
 *
 * Single source of truth shared by:
 *   - Platform/Itel/P13001LPkg/Experimental/TeeProbe/TeeProbe.c   (Stage 0)
 *   - Platform/Itel/P13001LPkg/TrustZone/P13FtpmCore/             (S-EL1 fTPM)
 *   - Platform/Itel/P13001LPkg/Experimental/FtpmAcpi/             (UEFI ACPI/CRB)
 */
#ifndef P13_FTPM_SMC_ABI_H_
#define P13_FTPM_SMC_ABI_H_

#include <stdint.h>

/* ---- Stock ATF / TrustKernel SMCs (verified in P13001L/tee.img) ---- */
#define P13_SMC_MTK_GET_RND_32       0x8200026Au
#define P13_SMC_MTK_GET_RND_64       0xC200026Au
#define P13_SMC_MTK_GET_RND_MAGIC    0x74726E67u  /* 'trng' in x1 */

#define P13_SMC_TKCORE_GET_OS_REV    0xB2000001u  /* returns x0=major(10), x1=minor(17) */
#define P13_SMC_TRUSTED_OS_UID       0xBF00FF01u  /* 128-bit Trusted OS UID */
#define P13_SMC_TRUSTED_OS_REV       0xBF00FF03u  /* Trusted OS revision */

/* ---- Path C2 Custom Fast SMC ABI (OEN 0x32, routed verbatim by stock ATF) ---- */
#define P13_SMC_FTPM_REGISTER_CRB    0xB2005710u
#define P13_SMC_FTPM_CRB_START       0xB2005711u  /* ACPI TPM2 Start Method 11 SmcFunctionId */
#define P13_SMC_FTPM_SEED_ENTROPY    0xB2005712u
#define P13_SMC_FTPM_NV_SYNC         0xB2005713u

#define P13_FTPM_ABI_VERSION         0x00010000u  /* v1.0 */
#define P13_FTPM_MAGIC               0x50313354u  /* 'P13T' */

/* P13_SMC_FTPM_NV_SYNC sub-operations (x1) */
#define P13_FTPM_OP_GET_STATUS       0u
#define P13_FTPM_OP_NV_EXPORT        1u
#define P13_FTPM_OP_NV_IMPORT        2u
#define P13_FTPM_OP_GET_DIAG         3u

/* Status bitmask returned in x1 by P13_FTPM_OP_GET_STATUS and REGISTER_CRB */
#define P13_FTPM_STAT_INITIALIZED    (1u << 0)
#define P13_FTPM_STAT_CRB_REGISTERED (1u << 1)
#define P13_FTPM_STAT_TPM_STARTED    (1u << 2)
#define P13_FTPM_STAT_ENTROPY_SEEDED (1u << 3)
#define P13_FTPM_STAT_NV_DIRTY       (1u << 4)
#define P13_FTPM_STAT_MSTPM_ENGINE   (1u << 5)    /* 1 = real ms-tpm-20-ref, 0 = smoke only */
#define P13_FTPM_STAT_RPMB_KEY_BOUND (1u << 6)
#define P13_FTPM_STAT_NV_LOADED      (1u << 7)

/* SMCCC return codes */
#define P13_SMCCC_OK                 0LL
#define P13_SMCCC_NOT_SUPPORTED      (-1LL)
#define P13_SMCCC_INVALID_PARAM      (-2LL)
#define P13_SMCCC_MAP_FAILED         (-3LL)
#define P13_SMCCC_BUSY               (-4LL)
#define P13_SMCCC_AUTH_FAILED        (-5LL)
#define P13_SMCCC_INTERNAL_ERROR     (-6LL)

/* ---- TCG PC Client Platform TPM Profile (PTP) CRB 4 KiB Register Map ---- */
#define P13_CRB_PAGE_SIZE            0x1000u
#define P13_CRB_LOC_STATE            0x000u
#define P13_CRB_LOC_CTRL             0x008u
#define P13_CRB_LOC_STS              0x00Cu
#define P13_CRB_INTF_ID              0x030u
#define P13_CRB_INTF_ID_HI           0x034u
#define P13_CRB_CTRL_EXT             0x038u
#define P13_CRB_CTRL_REQ             0x040u  /* ACPI TPM2 AddressOfControlArea = CRB_PA + 0x40 */
#define P13_CRB_CTRL_STS             0x044u
#define P13_CRB_CTRL_CANCEL          0x048u
#define P13_CRB_CTRL_START           0x04Cu
#define P13_CRB_CTRL_INT_ENABLE      0x050u
#define P13_CRB_CTRL_INT_STS         0x054u
#define P13_CRB_CTRL_CMD_SIZE        0x058u
#define P13_CRB_CTRL_CMD_LADDR       0x05Cu
#define P13_CRB_CTRL_CMD_HADDR       0x060u
#define P13_CRB_CTRL_RSP_SIZE        0x064u
#define P13_CRB_CTRL_RSP_LADDR       0x068u
#define P13_CRB_CTRL_RSP_HADDR       0x06Cu
#define P13_CRB_DATA_BUFFER          0x080u
#define P13_CRB_DATA_BUFFER_SIZE     (P13_CRB_PAGE_SIZE - P13_CRB_DATA_BUFFER) /* 3968 bytes */

/* CRB register bit definitions (TCG PC Client PTP Spec) */
#define P13_CRB_LOC_STATE_ESTAB      (1u << 0)
#define P13_CRB_LOC_STATE_ASSIGNED   (1u << 1)
#define P13_CRB_LOC_STATE_REG_VALID  (1u << 7)

#define P13_CRB_LOC_CTRL_REQ_ACCESS  (1u << 0)
#define P13_CRB_LOC_CTRL_RELINQUISH  (1u << 1)

#define P13_CRB_LOC_STS_GRANTED      (1u << 0)

/* InterfaceType = 1 (CRB), InterfaceVersion = 1, CapLocality = 0, CapCRBIdleBypass = 1, CapDataXferSizeSupport = 3 (64B), CapFIFO = 0, CapCRB = 1 */
#define P13_CRB_INTF_ID_VALUE        0x00004121u
/* VID = 0x1414 (Microsoft/Reference fTPM) or 0x5031 ('P1' custom) -> use standard TCG 0x1014/0x4D53? Keep 'P1' = 0x5031, DID = 0x3001 */
#define P13_CRB_INTF_ID_HI_VALUE     0x30015031u

#define P13_CRB_CTRL_REQ_CMD_READY   (1u << 0)
#define P13_CRB_CTRL_REQ_GO_IDLE     (1u << 1)

#define P13_CRB_CTRL_STS_ERROR       (1u << 0)
#define P13_CRB_CTRL_STS_TPM_IDLE    (1u << 1)

#define P13_CRB_CTRL_START_BIT       (1u << 0)

/* ---- Sealed NV Blob Header Format (AES-256-GCM authenticated) ---- */
#define P13_FTPM_NV_BLOB_MAGIC       0x4E565031u  /* '1PVN' */
#define P13_FTPM_NV_BLOB_VERSION     1u
#define P13_FTPM_NV_NONCE_SIZE       12u
#define P13_FTPM_NV_TAG_SIZE         16u

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint64_t monotonic_counter;
  uint32_t plaintext_size;
  uint32_t flags;
  uint8_t  nonce[P13_FTPM_NV_NONCE_SIZE];
  uint8_t  tag[P13_FTPM_NV_TAG_SIZE];
  uint32_t reserved;
  /* followed immediately by plaintext_size bytes of AES-256-GCM ciphertext */
} P13_FTPM_NV_BLOB_HEADER;

#define P13_FTPM_NV_BLOB_HEADER_SIZE 56u

#endif /* P13_FTPM_SMC_ABI_H_ */
