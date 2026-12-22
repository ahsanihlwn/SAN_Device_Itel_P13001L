/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Standalone zero-CRT ARM64 Windows CLI diagnostic tool for Mtk6366Aw87391Audio.sys.
 * Usage:
 *   mtkaudstat.exe              (print full telemetry & register status)
 *   mtkaudstat.exe --sgen on    (enable MT6789 AFE hardware sine-gen tone)
 *   mtkaudstat.exe --sgen off   (disable MT6789 AFE hardware sine-gen tone)
 *   mtkaudstat.exe --mute on|off
 */
#include <windows.h>
#include <stdint.h>
#include "MtkAudioIoctl.h"

static HANDLE gOut;

static void PrintStr(const char *s) {
  DWORD n = 0, w = 0;
  while (s[n]) n++;
  if (n) WriteFile(gOut, s, n, &w, NULL);
}

static void PrintHex32(uint32_t v) {
  static const char kHex[] = "0123456789ABCDEF";
  char buf[11];
  int i;
  buf[0] = '0'; buf[1] = 'x';
  for (i = 0; i < 8; ++i) buf[2 + i] = kHex[(v >> ((7 - i) * 4)) & 0xFu];
  buf[10] = 0;
  PrintStr(buf);
}

static void PrintHex8(uint8_t v) {
  static const char kHex[] = "0123456789ABCDEF";
  char buf[5];
  buf[0] = '0'; buf[1] = 'x';
  buf[2] = kHex[(v >> 4) & 0xFu];
  buf[3] = kHex[v & 0xFu];
  buf[4] = 0;
  PrintStr(buf);
}

static void PrintU64(uint64_t v) {
  char tmp[24], out[24];
  int n = 0, i;
  if (v == 0) { PrintStr("0"); return; }
  while (v > 0 && n < 22) {
    tmp[n++] = (char)('0' + (v % 10));
    v /= 10;
  }
  for (i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
  out[n] = 0;
  PrintStr(out);
}

static void PrintI32(int32_t v) {
  if (v < 0) {
    PrintStr("-");
    PrintU64((uint64_t)(-(int64_t)v));
  } else {
    PrintU64((uint64_t)v);
  }
}

static int HasSubstrA(const char *hay, const char *ndl) {
  int i, j;
  for (i = 0; hay[i]; ++i) {
    for (j = 0; ndl[j]; ++j) {
      if (hay[i + j] != ndl[j]) break;
    }
    if (!ndl[j]) return 1;
  }
  return 0;
}

void mainCRTStartup(void) {
  HANDLE h;
  DWORD ret = 0;
  const char *cmd = GetCommandLineA();
  MTK_AUD_TELEMETRY t;
  DWORD access = GENERIC_READ;

  gOut = GetStdHandle(STD_OUTPUT_HANDLE);
  if (HasSubstrA(cmd, "--sgen") || HasSubstrA(cmd, "--mute") || HasSubstrA(cmd, "--mic-test")) {
    access |= GENERIC_WRITE;
  }

  h = CreateFileW(MTK_AUD_DEVICE_PATH_WIN32, access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                  NULL, OPEN_EXISTING, 0, NULL);
  if (h == INVALID_HANDLE_VALUE) {
    PrintStr("ERR: Cannot open \\\\.\\MtkAw87391Audio (err=");
    PrintU64(GetLastError());
    PrintStr(")\r\n");
    ExitProcess(1);
  }

  if (HasSubstrA(cmd, "--sgen on")) {
    MTK_AUD_SINEGEN_REQ req = { 1u };
    if (!DeviceIoControl(h, IOCTL_MTK_AUD_SINEGEN, &req, sizeof(req), NULL, 0, &ret, NULL)) {
      PrintStr("ERR: IOCTL_MTK_AUD_SINEGEN(on) failed err=");
      PrintU64(GetLastError());
      PrintStr("\r\n");
      CloseHandle(h);
      ExitProcess(2);
    }
    PrintStr("SINEGEN=ON\r\n");
  } else if (HasSubstrA(cmd, "--sgen off")) {
    MTK_AUD_SINEGEN_REQ req = { 0u };
    if (!DeviceIoControl(h, IOCTL_MTK_AUD_SINEGEN, &req, sizeof(req), NULL, 0, &ret, NULL)) {
      PrintStr("ERR: IOCTL_MTK_AUD_SINEGEN(off) failed err=");
      PrintU64(GetLastError());
      PrintStr("\r\n");
      CloseHandle(h);
      ExitProcess(2);
    }
    PrintStr("SINEGEN=OFF\r\n");
  } else if (HasSubstrA(cmd, "--mute on")) {
    MTK_AUD_VOLUME_REQ req = { 0, 1u };
    (void)DeviceIoControl(h, IOCTL_MTK_AUD_SET_VOLUME, &req, sizeof(req), NULL, 0, &ret, NULL);
    PrintStr("MUTE=ON\r\n");
  } else if (HasSubstrA(cmd, "--mute off")) {
    MTK_AUD_VOLUME_REQ req = { 0, 0u };
    (void)DeviceIoControl(h, IOCTL_MTK_AUD_SET_VOLUME, &req, sizeof(req), NULL, 0, &ret, NULL);
    PrintStr("MUTE=OFF\r\n");
  } else if (HasSubstrA(cmd, "--mic-test")) {
    MTK_AUD_MIC_TEST_REQ req = { 400u, 3u };
    MTK_AUD_MIC_TEST_RESP resp;
    DWORD i;
    if (!DeviceIoControl(h, IOCTL_MTK_AUD_MIC_TEST, &req, sizeof(req), &resp, sizeof(resp), &ret, NULL) ||
        ret < sizeof(resp)) {
      PrintStr("ERR: IOCTL_MTK_AUD_MIC_TEST failed err=");
      PrintU64(GetLastError());
      PrintStr("\r\n");
      CloseHandle(h);
      ExitProcess(4);
    }
    PrintStr("MIC_HW_TEST StatusOk="); PrintU64(resp.StatusOk);
    PrintStr(" DurMs="); PrintU64(resp.DurationMs);
    PrintStr(" PgaIdx="); PrintU64(resp.PgaGainIdx);
    PrintStr(" Frames="); PrintU64(resp.FramesSampled);
    PrintStr(" CurMoved="); PrintU64(resp.CurMoved);
    PrintStr(" IrqDelta="); PrintU64(resp.IrqDelta);
    PrintStr(" PmicErrDelta="); PrintU64(resp.PmicErrDelta);
    PrintStr("\r\n");
    PrintStr("  VUL12_CUR "); PrintHex32(resp.CurStart); PrintStr(" -> "); PrintHex32(resp.CurEnd);
    PrintStr(" | L[min="); PrintI32(resp.MinL); PrintStr(" max="); PrintI32(resp.MaxL);
    PrintStr(" avgAbs="); PrintU64(resp.AvgAbsL); PrintStr(" nz="); PrintU64(resp.NonZeroSamplesL);
    PrintStr("] R[min="); PrintI32(resp.MinR); PrintStr(" max="); PrintI32(resp.MaxR);
    PrintStr(" avgAbs="); PrintU64(resp.AvgAbsR); PrintStr(" nz="); PrintU64(resp.NonZeroSamplesR);
    PrintStr("]\r\n");
    PrintStr("  AFE UL_SRC="); PrintHex32(resp.RegAfeUlSrcCon0);
    PrintStr(" UL_DL="); PrintHex32(resp.RegAfeUlDlCon0);
    PrintStr(" VUL12_CON0="); PrintHex32(resp.RegAfeVul12Con0);
    PrintStr(" AGENT_ON="); PrintHex32(resp.RegAfeAgentOn);
    PrintStr(" TOP_CON0="); PrintHex32(resp.RegAfeTopCon0);
    PrintStr("\r\n");
    PrintStr("  PMIC ANA0="); PrintHex32(resp.RegPmicAna0);
    PrintStr(" ANA1="); PrintHex32(resp.RegPmicAna1);
    PrintStr(" ANA9="); PrintHex32(resp.RegPmicAna9);
    PrintStr(" ANA12="); PrintHex32(resp.RegPmicAna12);
    PrintStr(" UL_SRC="); PrintHex32(resp.RegPmicUlSrc);
    PrintStr(" MODE3="); PrintHex32(resp.RegPmicGpioMode3);
    PrintStr("\r\n  Samples(L/R):");
    for (i = 0; i < 8u; ++i) {
      PrintStr(" "); PrintI32(resp.FirstSamples[i * 2u]); PrintStr("/"); PrintI32(resp.FirstSamples[i * 2u + 1u]);
    }
    PrintStr("\r\n");
  }

  if (!DeviceIoControl(h, IOCTL_MTK_AUD_GET_TELEMETRY, NULL, 0, &t, sizeof(t), &ret, NULL) ||
      ret < sizeof(t)) {
    PrintStr("ERR: IOCTL_MTK_AUD_GET_TELEMETRY failed err=");
    PrintU64(GetLastError());
    PrintStr("\r\n");
    CloseHandle(h);
    ExitProcess(3);
  }

  PrintStr("MT6789 Audio Telemetry v"); PrintU64(t.Version);
  PrintStr(" Started="); PrintU64(t.Started);
  PrintStr(" D="); PrintU64(t.PowerStateD);
  PrintStr(" BatProxy="); PrintU64(t.BatteryProxyReady);
  PrintStr("\r\n");

  PrintStr("  AW87559 L(0x58)="); PrintHex8(t.AmpLeftId);
  PrintStr(" present="); PrintU64(t.AmpLeftPresent);
  PrintStr(" | R(0x59)="); PrintHex8(t.AmpRightId);
  PrintStr(" present="); PrintU64(t.AmpRightPresent);
  PrintStr(" | AmpsOn="); PrintU64(t.AmpsEnabled);
  PrintStr(" CodecOn="); PrintU64(t.CodecEnabled);
  PrintStr("\r\n");

  PrintStr("  Stream Active="); PrintU64(t.StreamActive);
  PrintStr(" Running="); PrintU64(t.StreamRunning);
  PrintStr(" SineGen="); PrintU64(t.SineGenEnabled);
  PrintStr(" Rate="); PrintU64(t.SampleRate);
  PrintStr(" Buf="); PrintU64(t.BufBytes);
  PrintStr(" PeriodF="); PrintU64(t.PeriodFrames);
  PrintStr(" Notif="); PrintU64(t.NotifCount);
  PrintStr("\r\n");

  PrintStr("  Volume dB="); PrintI32(t.VolumeDbFixed / 65536);
  PrintStr(" GainQ15="); PrintU64(t.GainQ15);
  PrintStr(" Muted="); PrintU64(t.Muted);
  PrintStr(" ZcdIdx="); PrintU64(t.ZcdGainIdx);
  PrintStr("\r\n");

  PrintStr("  Counters Irq="); PrintU64(t.IrqCount);
  PrintStr(" Dpc="); PrintU64(t.DpcCount);
  PrintStr(" NotifFired="); PrintU64(t.NotifFiredCount);
  PrintStr(" PlayBytes="); PrintU64(t.TotalPlayBytes);
  PrintStr(" Dl1Pos="); PrintU64(t.LiveDl1PosBytes);
  PrintStr(" Err(pmic/i2c6)="); PrintU64(t.PmicErrCount); PrintStr("/"); PrintU64(t.I2c6ErrCount);
  PrintStr("\r\n");

  PrintStr("  Regs DAC_CON0="); PrintHex32(t.RegAfeDacCon0);
  PrintStr(" AGENT_ON="); PrintHex32(t.RegAfeAgentOn);
  PrintStr(" DL1_CUR="); PrintHex32(t.RegAfeDl1Cur);
  PrintStr(" VUL12_CUR="); PrintHex32(t.RegAfeVul12Cur);
  PrintStr(" APLL2_CON0="); PrintHex32(t.RegApll2Con0);
  PrintStr(" APLL2_CON2="); PrintHex32(t.RegApll2Con2);
  PrintStr("\r\n");
  PrintStr("  Capture Active="); PrintU64(t.CapStreamActive);
  PrintStr(" Running="); PrintU64(t.CapStreamRunning);
  PrintStr(" MicCodec="); PrintU64(t.MicCodecEnabled);
  PrintStr(" AfeUl="); PrintU64(t.AfeUlRunning);
  PrintStr(" MicDb="); PrintI32(t.MicVolumeDbFixed / 65536);
  PrintStr(" PgaIdx="); PrintU64(t.MicPgaGainIdx);
  PrintStr(" MicMuted="); PrintU64(t.MicMuted);
  PrintStr(" UlIrq="); PrintU64(t.UlIrqCount);
  PrintStr(" CapNotif="); PrintU64(t.CapNotifFiredCount);
  PrintStr(" CapBytes="); PrintU64(t.TotalCapBytes);
  PrintStr("\r\n");

  CloseHandle(h);
  ExitProcess(0);
}
