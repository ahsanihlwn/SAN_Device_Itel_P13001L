/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Board-Specific MIPI CSI-2 Camera Sensor Profiles (SK Hynix HI1333 + Samsung S5K4HAYX).
 * Derived 100% from stock imgsensor_isp6s.ko, libcameracustom.so, 0.dts, and live CAMPROBE v3 silicon reads.
 */
#ifndef CAMERA_SENSOR_PROFILES_H_
#define CAMERA_SENSOR_PROFILES_H_

#include <stdint.h>

/* Single register write or delay operation (len=4: 16-bit reg + 16-bit BE val;
 * len=3: 16-bit reg + 8-bit val; len=0: delay val microseconds). */
typedef struct {
  uint16_t reg;
  uint16_t val;
  uint8_t  len;
} CAM_SENSOR_REG_OP;

typedef enum {
  CAM_BAYER_BGGR = 0,
  CAM_BAYER_GBRG = 1,
  CAM_BAYER_GRBG = 2,
  CAM_BAYER_RGGB = 3
} CAM_BAYER_ORDER;

typedef enum {
  CAM_SENSOR_SLOT_REAR  = 0,
  CAM_SENSOR_SLOT_FRONT = 1,
  CAM_SENSOR_SLOT_COUNT = 2
} CAM_SENSOR_SLOT;

typedef struct {
  const char      *name;
  const char      *vendor;
  uint32_t         slot;
  uint32_t         i2c_region_idx;   /* 0=I2C2, 1=I2C4, 2=I2C8 */
  uint8_t          i2c_addr7;        /* 7-bit I2C address */
  uint16_t         chip_id_reg;
  uint16_t         chip_id_expect;
  uint8_t          chip_id_le;       /* 1 if low byte at chip_id_reg (HI1333), 0 if BE (S5K4HAYX) */
  uint8_t          reg_val_bytes;    /* 2 for HI1333 (16-bit val), 1 for S5K4HAYX (8-bit val) */
  uint32_t         csi_port;         /* 1=CSI_PORT_1 (Rear), 0=CSI_PORT_0 (Front) */
  uint32_t         seninf_idx;       /* 2=SENINF_3 (Rear), 0=SENINF_1 (Front) */
  uint32_t         seninf_mux_idx;   /* 2=MUX_2 (Rear), 0=MUX_0 (Front) */
  uint32_t         camsv_idx;        /* 0=CAMSV2 (0x1A092000), 1=CAMSV3 (0x1A093000) */
  uint32_t         gpio_mclk;
  uint32_t         gpio_rst;
  uint32_t         gpio_pdn;
  uint32_t         preview_width;
  uint32_t         preview_height;
  uint32_t         bayer_order;
  uint32_t         mipi_lanes;
  uint32_t         mipi_data_rate_mbps;
  uint16_t         stream_reg;
  uint16_t         stream_on_val;
  uint16_t         stream_off_val;
  uint8_t          stream_op_len;
  uint32_t         orientation_deg;
} CAM_SENSOR_PROFILE;

/* Shared external board camera LDO GPIOs (0.dts: GPIO Mode 0 Output HIGH = ON) */
#define CAM_BOARD_GPIO_VCAMAF   156u
#define CAM_BOARD_GPIO_VCAMA    157u
#define CAM_BOARD_GPIO_VCAMD    158u
#define CAM_BOARD_GPIO_VCAMIO   159u

static const CAM_SENSOR_PROFILE gCameraSensorProfiles[CAM_SENSOR_SLOT_COUNT] = {
  /* Slot 0: Rear Main — SK Hynix HI1333 (live silicon verified: I2C8 @ 0x20, [0x0F16]=0x3313 -> 0x1333) */
  {
    "HI1333 Rear Camera (13MP)",
    "SK Hynix",
    CAM_SENSOR_SLOT_REAR,
    2u,                 /* I2C8 (0x11EB2000) */
    0x20u,              /* 7-bit 0x20 (8-bit W=0x40) */
    0x0F16u,
    0x1333u,
    1u,                 /* LE: 0x0F16=0x33, 0x0F17=0x13 */
    2u,                 /* 16-bit register values */
    1u,                 /* CSI_PORT_1 */
    2u,                 /* SENINF_3 (0x1A006200) */
    2u,                 /* SENINF_MUX_2 (0x1A006D00) */
    0u,                 /* CAMSV2 (0x1A092000) */
    128u,               /* CMMCLK2 = GPIO 128 (Mode 1) */
    20u,                /* RST = GPIO 20 (Active HIGH) */
    19u,                /* PDN = GPIO 19 */
    2104u,
    1560u,
    CAM_BAYER_GRBG,
    4u,
    720u,               /* HI1333 preview ~720 Mbps/lane (<= 800 Mbps -> dphy bit29=1) */
    0x0A00u,
    0x0100u,
    0x0000u,
    4u,
    90u
  },
  /* Slot 1: Front Sub — Samsung S5K4HAYX (live silicon verified: I2C4 @ 0x10, [0x0000]=0x48AB) */
  {
    "S5K4HAYX Front Camera (8MP)",
    "Samsung",
    CAM_SENSOR_SLOT_FRONT,
    1u,                 /* I2C4 (0x11EB1000) */
    0x10u,              /* 7-bit 0x10 (8-bit W=0x20) */
    0x0000u,
    0x48ABu,
    0u,                 /* BE: 0x0000=0x48, 0x0001=0xAB */
    1u,                 /* 8-bit register values */
    0u,                 /* CSI_PORT_0 */
    0u,                 /* SENINF_1 (0x1A004200) */
    0u,                 /* SENINF_MUX_0 (0x1A004D00) */
    0u,                 /* CAMSV2 (0x1A092000; single active stream shares proven CAMSV2) */
    126u,               /* CMMCLK0 = GPIO 126 (Mode 1) */
    16u,                /* RST = GPIO 16 (Active HIGH) */
    17u,                /* PDN = GPIO 17 */
    3264u,
    2448u,
    CAM_BAYER_GRBG,
    4u,
    668u,               /* S5K4HAYX preview 668 Mbps/lane (0x0820=0x029C, <= 800 Mbps -> dphy bit29=1) */
    0x0100u,
    0x0001u,
    0x0000u,
    3u,
    270u
  }
};

#endif /* CAMERA_SENSOR_PROFILES_H_ */
