/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Freestanding AW35615 (FUSB302B-compatible) Type-C CC Rp current-advertisement
 * detector and USB-PD 2.0/3.0 Fixed-PDO Sink negotiator on I2C5 (7-bit 0x22).
 *
 * Register map verified from shipped MT6789 aw35615_whole.ko and native
 * TypecSinkSense hardware checks.
 */
#ifndef AW35615_TYPEC_PD_H_
#define AW35615_TYPEC_PD_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AW35615_MAX_PDOS      7U
#define MTK_BAT_PD_MAX_SAFE_MV        9000U  /* 9V/2A (18W) factory fast-charge cap */
#define MTK_BAT_PD_MAX_SAFE_MA_5V     3000U
#define MTK_BAT_PD_MAX_SAFE_MA_9V     2200U

typedef struct {
  void *ctx;
  int (*read_bytes)(void *ctx, uint8_t reg, uint8_t *buf, uint32_t len);
  int (*write_bytes)(void *ctx, uint8_t reg, const uint8_t *buf, uint32_t len);
  void (*delay_us)(void *ctx, uint32_t us);
} AW35615_IO;

typedef struct {
  uint8_t  detected;         /* 1 if AW35615 ACKed valid DEVICE_ID */
  uint8_t  device_id;        /* reg 0x01 */
  uint8_t  cc1_bc_lvl;       /* 0=open, 1=Rp-Def, 2=Rp-1.5A, 3=Rp-3.0A */
  uint8_t  cc2_bc_lvl;
  uint8_t  active_cc;        /* 0=none, 1=CC1, 2=CC2 */
  uint8_t  vbus_ok;          /* STATUS0 bit 7 */
  uint16_t rp_ma;            /* 0, 500, 1500, or 3000 */

  uint8_t  pd_attempted;     /* 1 once PD negotiation attempted on this VBUS attach */
  uint8_t  pd_contract_ok;   /* 1 if Source Accepted + PS_RDY received */
  uint8_t  pd_pdo_count;     /* Number of Source PDOs received */
  uint8_t  pd_selected_idx;  /* 1-based Object Position selected */
  uint16_t pd_mv;            /* Negotiated voltage (e.g. 5000 or 9000 mV) */
  uint16_t pd_ma;            /* Negotiated current (e.g. 2000 or 3000 mA) */
  uint8_t  pd_msg_id;        /* Running 3-bit PD MessageID */
  uint8_t  reserved[3];
  uint32_t pd_src_pdos[AW35615_MAX_PDOS];
} AW35615_TYPEC_PD_STATE;

void Aw35615TypecPdResetState(AW35615_TYPEC_PD_STATE *st);

/* Pure protocol helpers (unit-tested with GCC UBSan) */
uint32_t Mtk6366PdSelectFixedPdo(const uint32_t *pdos, uint32_t count,
                             uint32_t max_mv,
                             uint8_t *out_obj_pos,
                             uint16_t *out_mv,
                             uint16_t *out_ma);

uint32_t Mtk6366PdBuildFixedRdo(uint8_t obj_pos, uint16_t op_ma, uint16_t max_ma);

/* Hardware operations over I2C5 */
int Aw35615TypecPdProbeAndSenseCc(const AW35615_IO *io, AW35615_TYPEC_PD_STATE *st);
int Aw35615TypecPdTryNegotiateSink(const AW35615_IO *io, AW35615_TYPEC_PD_STATE *st);

#ifdef __cplusplus
}
#endif

#endif /* AW35615_TYPEC_PD_H_ */
