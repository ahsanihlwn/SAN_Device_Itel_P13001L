/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Shared user/kernel diagnostic IOCTL contract for Mtk6366Aw87391Audio.sys.
 */
#ifndef MTK_AUDIO_IOCTL_H_
#define MTK_AUDIO_IOCTL_H_

#ifdef _KERNEL_MODE
#include <ntddk.h>
#else
#include <windows.h>
#include <winioctl.h>
#endif
#include <stdint.h>

#define MTK_AUD_DEVICE_PATH_WIN32   L"\\\\.\\MtkAw87391Audio"
#define MTK_AUD_DOS_DEVICE_NAME     L"\\DosDevices\\MtkAw87391Audio"
#define MTK_AUD_NT_DEVICE_NAME      L"\\Device\\MtkAw87391AudioCtl"

#define FILE_DEVICE_MTK_AUD         0x8054U

#define IOCTL_MTK_AUD_GET_TELEMETRY \
  CTL_CODE(FILE_DEVICE_MTK_AUD, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_MTK_AUD_SINEGEN \
  CTL_CODE(FILE_DEVICE_MTK_AUD, 0x801, METHOD_BUFFERED, FILE_WRITE_ACCESS)

#define IOCTL_MTK_AUD_SET_VOLUME \
  CTL_CODE(FILE_DEVICE_MTK_AUD, 0x802, METHOD_BUFFERED, FILE_WRITE_ACCESS)

#define IOCTL_MTK_AUD_MIC_TEST \
  CTL_CODE(FILE_DEVICE_MTK_AUD, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

/* KernelMode-only strictly allowlisted AW35615 Type-C CC controller (I2C6 7-bit 0x22)
 * register proxy for MtkMusb20Host.sys. Cannot access AW87559/AW87391 speaker amps. */
#define IOCTL_MTK_AUD_I2C6_AW35615_XFER \
  CTL_CODE(FILE_DEVICE_MTK_AUD, 0x804, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

#define MTK_AUD_AW35615_MAX_BYTES   7U

typedef struct _MTK_AUD_AW35615_REQ {
  uint8_t  IsWrite;          /* 0 = read, 1 = write */
  uint8_t  Reg;              /* AW35615 register address (0x00..0x43) */
  uint8_t  Len;              /* 1..MTK_AUD_AW35615_MAX_BYTES */
  uint8_t  Reserved;
  uint8_t  Data[MTK_AUD_AW35615_MAX_BYTES];
} MTK_AUD_AW35615_REQ;

typedef struct _MTK_AUD_AW35615_RESP {
  uint32_t StatusOk;
  uint8_t  Len;
  uint8_t  Reserved[3];
  uint8_t  Data[MTK_AUD_AW35615_MAX_BYTES];
} MTK_AUD_AW35615_RESP;

#define MTK_AUD_TELEMETRY_VERSION   2U

typedef struct _MTK_AUD_TELEMETRY {
  uint32_t Version;
  uint32_t Size;
  uint32_t Started;
  uint32_t PowerStateD;      /* 1 = D0, 4 = D3 */
  uint32_t StreamActive;
  uint32_t StreamRunning;
  uint32_t SineGenEnabled;

  /* Hardware detection & codec/amp state */
  uint8_t  AmpLeftPresent;
  uint8_t  AmpRightPresent;
  uint8_t  AmpLeftId;
  uint8_t  AmpRightId;
  uint8_t  CodecEnabled;
  uint8_t  AmpsEnabled;
  uint8_t  AfeRunning;
  uint8_t  Muted;

  uint8_t  BatteryProxyReady;
  uint8_t  ZcdGainIdx;
  uint16_t GainQ15;
  int32_t  VolumeDbFixed;    /* 1/65536 dB, -64..0 dB */

  /* Live AFE / IRQ / stream telemetry */
  uint32_t SampleRate;
  uint32_t BufBytes;
  uint32_t PeriodFrames;
  uint32_t NotifCount;
  uint32_t LiveDl1PosBytes;
  uint32_t IrqCount;
  uint32_t DpcCount;
  uint32_t NotifFiredCount;
  uint32_t PmicErrCount;
  uint32_t I2c6ErrCount;
  uint64_t TotalPlayBytes;

  /* Live register snapshots */
  uint32_t RegAfeDacCon0;
  uint32_t RegAfeAgentOn;
  uint32_t RegAfeDl1Cur;
  uint32_t RegApll2Con0;
  uint32_t RegApll2Con2;

  /* v2: Dual AMIC / VUL12 capture telemetry */
  uint32_t CapStreamActive;
  uint32_t CapStreamRunning;
  uint8_t  MicCodecEnabled;
  uint8_t  AfeUlRunning;
  uint8_t  MicMuted;
  uint8_t  MicPgaGainIdx;
  int32_t  MicVolumeDbFixed;
  uint32_t UlIrqCount;
  uint32_t CapNotifFiredCount;
  uint32_t LiveVul12PosBytes;
  uint32_t RegAfeVul12Cur;
  uint64_t TotalCapBytes;
} MTK_AUD_TELEMETRY;

typedef struct _MTK_AUD_MIC_TEST_REQ {
  uint32_t DurationMs;       /* clamped 50..1500 ms (default 300 ms) */
  uint32_t PgaGainIdx;       /* 0..4 (0/+6/+12/+18/+24 dB; default 3) */
} MTK_AUD_MIC_TEST_REQ;

typedef struct _MTK_AUD_MIC_TEST_RESP {
  uint32_t StatusOk;
  uint32_t DurationMs;
  uint32_t PgaGainIdx;
  uint32_t FramesSampled;
  uint32_t CurStart;
  uint32_t CurEnd;
  uint32_t CurMoved;
  uint32_t IrqDelta;
  uint32_t PmicErrDelta;
  int32_t  MinL;
  int32_t  MaxL;
  int32_t  MinR;
  int32_t  MaxR;
  uint32_t AvgAbsL;
  uint32_t AvgAbsR;
  uint32_t NonZeroSamplesL;
  uint32_t NonZeroSamplesR;
  /* Hardware register snapshots while active */
  uint32_t RegAfeUlSrcCon0;
  uint32_t RegAfeUlDlCon0;
  uint32_t RegAfeVul12Con0;
  uint32_t RegAfeAgentOn;
  uint32_t RegAfeTopCon0;
  uint16_t RegPmicAna0;
  uint16_t RegPmicAna1;
  uint16_t RegPmicAna9;
  uint16_t RegPmicAna12;
  uint16_t RegPmicUlSrc;
  uint16_t RegPmicGpioMode3;
  int16_t  FirstSamples[16]; /* 8 stereo L/R sample pairs */
} MTK_AUD_MIC_TEST_RESP;

typedef struct _MTK_AUD_SINEGEN_REQ {
  uint32_t Enable;           /* 0 = off, 1 = on */
} MTK_AUD_SINEGEN_REQ;

typedef struct _MTK_AUD_VOLUME_REQ {
  int32_t  VolumeDbFixed;    /* 1/65536 dB, clamped [-64*65536 .. 0] */
  uint32_t Muted;            /* 0 = unmuted, 1 = muted */
} MTK_AUD_VOLUME_REQ;

#endif /* MTK_AUDIO_IOCTL_H_ */
