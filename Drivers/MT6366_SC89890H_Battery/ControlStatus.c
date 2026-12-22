/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * ARM64 user-mode status & charger policy CLI tool (mtkbatstat.exe)
 * for Mtk6366Sc89890hBat.sys (Windows Battery Miniclass + SC89890H Charger Driver).
 *
 * Usage:
 *   mtkbatstat.exe                       Show live battery & charger telemetry
 *   mtkbatstat.exe --policy <mode>       auto | usb500 | ac1500 | ac2050 | ac3000 | off | readonly
 *   mtkbatstat.exe --reanchor            Re-anchor SOC from live IR-compensated OCV
 *   mtkbatstat.exe --profile <0|1>       Select DTBO battery profile (0 or 1)
 *   mtkbatstat.exe --gpu-rails           Read the MT6366 GPU regulator state
 */
#include <windows.h>
#include <stdint.h>
#include "MtkBatteryIoctl.h"

static void WriteStr(const char *s) {
  DWORD n = 0, w = 0;
  HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
  while (s[n]) n++;
  if (h && h != INVALID_HANDLE_VALUE) WriteFile(h, s, n, &w, NULL);
}

static void WriteU32(uint32_t v) {
  char buf[16];
  int i = 0;
  if (v == 0U) { WriteStr("0"); return; }
  while (v > 0U && i < 15) { buf[i++] = (char)('0' + (v % 10U)); v /= 10U; }
  while (i > 0) { char c[2] = { buf[--i], 0 }; WriteStr(c); }
}

static void WriteI32(int32_t v) {
  if (v < 0) { WriteStr("-"); WriteU32((uint32_t)(-(int64_t)v)); }
  else WriteU32((uint32_t)v);
}

static void WriteHex8(uint8_t v) {
  static const char hx[] = "0123456789ABCDEF";
  char b[3] = { hx[(v >> 4) & 0xF], hx[v & 0xF], 0 };
  WriteStr(b);
}

static void WriteDeci(int32_t v) {
  uint32_t mag;
  if (v < 0) { WriteStr("-"); mag = (uint32_t)(-(int64_t)v); }
  else mag = (uint32_t)v;
  WriteU32(mag / 10U);
  WriteStr(".");
  WriteU32(mag % 10U);
}

static int StrEq(const char *a, const char *b) {
  while (*a && *b && *a == *b) { a++; b++; }
  return *a == 0 && *b == 0;
}

static int ParseU32(const char *s, uint32_t *out) {
  uint32_t v = 0;
  if (!s || !*s) return 0;
  while (*s) {
    if (*s < '0' || *s > '9') return 0;
    v = v * 10U + (uint32_t)(*s - '0');
    s++;
  }
  *out = v;
  return 1;
}

static const char *AnchorName(uint32_t a) {
  switch (a) {
    case 1: return "PERSIST_CONTINUOUS";
    case 2: return "OCV_RTC_BLENDED";
    case 3: return "OCV_LIVE";
    case 4: return "CHRG_DONE_FULL";
    case 5: return "MANUAL_OCV";
    default: return "NONE";
  }
}

static const char *PolicyName(uint32_t p) {
  switch (p) {
    case 0: return "AUTO";
    case 1: return "USB500";
    case 2: return "AC1500";
    case 3: return "AC2050";
    case 4: return "AC3000";
    case 5: return "CHARGE_OFF";
    case 6: return "READ_ONLY";
    default: return "UNKNOWN";
  }
}

static const char *JeitaName(uint32_t z) {
  switch (z) {
    case 1: return "COLD(STOP)";
    case 2: return "COOL(4.2V/540mA)";
    case 3: return "NORMAL(4.4V)";
    case 4: return "WARM(4.2V/540mA)";
    case 5: return "HOT(STOP)";
    default: return "UNKNOWN(SAFE)";
  }
}

static const char *VbusStatName(uint8_t s) {
  switch (s) {
    case 0: return "NONE";
    case 1: return "USB_SDP";
    case 2: return "USB_CDP";
    case 3: return "USB_DCP";
    case 4: return "HVDCP";
    case 5: return "UNKNOWN_ADAPTER";
    case 6: return "NONSTD_ADAPTER";
    case 7: return "OTG";
    default: return "?";
  }
}

static const char *ChrgStatName(uint8_t s) {
  switch (s) {
    case 0: return "NOT_CHARGING";
    case 1: return "PRECHARGE";
    case 2: return "FAST_CHARGING";
    case 3: return "CHARGE_DONE";
    default: return "?";
  }
}

static void PrintTelemetry(const MTK_BAT_TELEMETRY *t) {
  uint32_t i;
  WriteStr("=== MT6789 Battery & SC89890H Charger Status ===\r\n");
  WriteStr("Running="); WriteU32(t->Running);
  WriteStr(" Samples="); WriteU32(t->SampleCount);
  WriteStr(" Profile=battery"); WriteU32(t->ProfileId);
  WriteStr(" Anchor="); WriteStr(AnchorName(t->AnchorSource));
  WriteStr(" Persist(L/S)="); WriteU32(t->PersistLoaded); WriteStr("/"); WriteU32(t->PersistSaved);
  WriteStr("\r\n");

  WriteStr("Windows SOC="); WriteU32(t->SocPercent); WriteStr("% (");
  WriteDeci((int32_t)t->SocPermille); WriteStr("%)  OCV_SOC=");
  WriteDeci((int32_t)t->OcvSocPermille); WriteStr("% (OCV=");
  WriteDeci((int32_t)t->OcvMvX10); WriteStr(" mV)\r\n");

  WriteStr("Energy="); WriteU32(t->RemainingMwh); WriteStr("/"); WriteU32(t->FullChargedMwh);
  WriteStr(" mWh  PowerState=0x"); WriteHex8((uint8_t)t->PowerState);
  WriteStr(" [");
  if (t->PowerState & 1U) WriteStr("ONLINE ");
  if (t->PowerState & 2U) WriteStr("DISCHARGING ");
  if (t->PowerState & 4U) WriteStr("CHARGING ");
  if (t->PowerState & 8U) WriteStr("CRITICAL ");
  WriteStr("]\r\n");

  WriteStr("VBAT="); WriteU32(t->VoltageMv); WriteStr(" mV (BATADC=");
  WriteU32(t->BatAdcMv); WriteStr(" mV)  IBAT=");
  WriteDeci(t->IbatMaX10); WriteStr(" mA  Rate=");
  WriteI32(t->RateMw); WriteStr(" mW  CAR=");
  WriteI32(t->CarUnits); WriteStr(" units (resync="); WriteU32(t->CarResyncCount); WriteStr(")\r\n");

  WriteStr("Temp=");
  if (t->TempValid) { WriteDeci(t->BatTempDeciC); WriteStr(" C"); }
  else WriteStr("INVALID");
  WriteStr(" (ADC="); WriteU32(t->BatTempMv); WriteStr(" mV)  Stored(RTC/CON0)=");
  WriteU32(t->RtcSocPct); WriteStr("/"); WriteU32(t->Con0SocPct); WriteStr("\r\n");

  WriteStr("Charger SC89890H: Valid="); WriteU32(t->ChargerValid);
  WriteStr(" PN="); WriteU32(t->ChipPn); WriteStr(" Rev="); WriteU32(t->ChipRev);
  WriteStr(" Policy="); WriteStr(PolicyName(t->ChargerPolicyMode));
  WriteStr(" JEITA="); WriteStr(JeitaName(t->JeitaZone)); WriteStr("\r\n");

  WriteStr("  VBUS="); WriteU32(t->VbusMv); WriteStr(" mV (GD="); WriteU32(t->VbusGd);
  WriteStr(" PG="); WriteU32(t->PgStat); WriteStr(") Type="); WriteStr(VbusStatName(t->VbusStat));
  WriteStr(" State="); WriteStr(ChrgStatName(t->ChrgStat));
  WriteStr(" Fault=0x"); WriteHex8(t->FaultReg); WriteStr("\r\n");

  WriteStr("  Limits: IINLIM="); WriteU32(t->IinlimMa); WriteStr(" mA  ICHG=");
  WriteU32(t->IchgMa); WriteStr(" mA  ICHGR_ADC="); WriteU32(t->ChgIchgrMa);
  WriteStr(" mA  VREG="); WriteU32(t->VregMv); WriteStr(" mV  VINDPM=");
  WriteU32(t->VindpmMv); WriteStr(" mV\r\n");

  WriteStr("  Flags: CHG_EN="); WriteU32(t->ChgConfig); WriteStr(" OTG="); WriteU32(t->OtgConfig);
  WriteStr(" HIZ="); WriteU32(t->EnHiz); WriteStr(" ILIM="); WriteU32(t->EnIlim);
  WriteStr(" CONV="); WriteU32(t->ConvRate); WriteStr(" WDT="); WriteU32(t->WatchdogBits);
  WriteStr(" VDPM="); WriteU32(t->VdpmStat); WriteStr(" IDPM="); WriteU32(t->IdpmStat);
  WriteStr("\r\n");

  WriteStr("  Faults/Counts: PwrapFault="); WriteU32(t->PwrapFault);
  WriteStr(" I2c5Fault="); WriteU32(t->I2c5Fault);
  WriteStr(" ChgQuarantine="); WriteU32(t->ChargerQuarantined);
  WriteStr(" ChgWrites="); WriteU32(t->ChargerWriteCount);
  WriteStr(" PwrapTx="); WriteU32(t->PwrapTxCount);
  WriteStr(" I2c5Tx="); WriteU32(t->I2c5TxCount); WriteStr("\r\n");

  WriteStr("  Regs[00..14]:");
  for (i = 0; i < 0x15U; ++i) { WriteStr(" "); WriteHex8(t->ChargerRawRegs[i]); }
  WriteStr("\r\n");

  WriteStr("Type-C/PD AW35615: Det="); WriteU32(t->AwDetected);
  WriteStr(" ID=0x"); WriteHex8(t->AwDeviceId);
  WriteStr(" CC1/CC2="); WriteU32(t->AwCc1Bc); WriteStr("/"); WriteU32(t->AwCc2Bc);
  WriteStr(" Act=CC"); WriteU32(t->AwActiveCc);
  WriteStr(" VBUS_OK="); WriteU32(t->AwVbusOk);
  WriteStr(" Rp="); WriteU32(t->AwRpMa); WriteStr(" mA\r\n");

  WriteStr("  USB-PD: Attempt="); WriteU32(t->PdAttempted);
  WriteStr(" OK="); WriteU32(t->PdContractOk);
  WriteStr(" Contract="); WriteU32(t->PdMv); WriteStr(" mV / ");
  WriteU32(t->PdMa); WriteStr(" mA (Obj="); WriteU32(t->PdSelectedIdx);
  WriteStr(" PDOs="); WriteU32(t->PdPdoCount); WriteStr(")\r\n");
}

static int SplitCmdLine(char *cmd, char **argv, int maxArgs) {
  int argc = 0;
  char *p = cmd;
  while (*p && argc < maxArgs) {
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) break;
    if (*p == '"') {
      p++;
      argv[argc++] = p;
      while (*p && *p != '"') p++;
      if (*p == '"') *p++ = 0;
    } else {
      argv[argc++] = p;
      while (*p && *p != ' ' && *p != '\t') p++;
      if (*p) *p++ = 0;
    }
  }
  return argc;
}

static void PrintGpuRailsStruct(const MTK_BAT_GPU_RAILS_RESP *rails) {
  /* Stock MT6366 voltage selector ranges are 500 mV with 6.25 mV steps. */
  WriteStr("GPU_RAILS VgpuEnabled="); WriteU32(rails->VgpuEnable & 1U);
  WriteStr(" VgpuOn="); WriteU32(rails->VgpuStatus & 1U);
  WriteStr(" VgpuSetUv="); WriteU32(500000U + 6250U * (rails->VgpuSelector & 0x7FU));
  WriteStr(" VsramEnabled="); WriteU32(rails->VsramEnable & 1U);
  WriteStr(" VsramOn="); WriteU32(rails->VsramStatus & 1U);
  WriteStr(" VsramSetUv="); WriteU32(500000U + 6250U * (rails->VsramSelector & 0x7FU));
  WriteStr(" VsramActiveUv="); WriteU32(500000U + 6250U * ((rails->VsramActiveSelector >> 8) & 0x7FU));
  WriteStr("\r\n");
}

static DWORD PrintGpuRails(HANDLE h) {
  MTK_BAT_GPU_RAILS_RESP rails;
  DWORD bytes = 0;
  if (!DeviceIoControl(h, IOCTL_MTK_BAT_READ_GPU_RAILS, NULL, 0, &rails, sizeof(rails), &bytes, NULL)) {
    WriteStr("ERROR: READ_GPU_RAILS failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
    return 4;
  }
  if (bytes != sizeof(rails) || rails.Size != sizeof(rails) || rails.Version != MTK_BAT_GPU_RAILS_VERSION) {
    WriteStr("ERROR: Unknown GPU rail status format.\r\n");
    return 4;
  }
  PrintGpuRailsStruct(&rails);
  return 0;
}

static DWORD SetGpuRails(HANDLE h, const char *argUv) {
  MTK_BAT_SET_GPU_RAILS_REQ req;
  MTK_BAT_GPU_RAILS_RESP rails;
  DWORD bytes = 0;
  uint32_t uv = 0;
  if (!ParseU32(argUv, &uv)) {
    WriteStr("ERROR: Invalid uV value (expected 850000..900000 step 6250)\r\n");
    return 2;
  }
  req.Magic = MTK_BAT_SET_GPU_RAILS_MAGIC;
  req.TargetUv = uv;
  if (!DeviceIoControl(h, IOCTL_MTK_BAT_SET_GPU_RAILS, &req, sizeof(req), &rails, sizeof(rails), &bytes, NULL)) {
    WriteStr("ERROR: SET_GPU_RAILS failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
    return 4;
  }
  if (bytes != sizeof(rails) || rails.Size != sizeof(rails) || rails.Version != MTK_BAT_GPU_RAILS_VERSION) {
    WriteStr("ERROR: Unknown GPU rail response format.\r\n");
    return 4;
  }
  WriteStr("SET_OK ");
  PrintGpuRailsStruct(&rails);
  return 0;
}

static DWORD PrintPollDiag(HANDLE h) {
  MTK_BAT_POLL_DIAG poll;
  DWORD bytes = 0;
  if (!DeviceIoControl(h, IOCTL_MTK_BAT_GET_POLL_DIAG, NULL, 0, &poll, sizeof(poll), &bytes, NULL)) {
    WriteStr("ERROR: GET_POLL_DIAG failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
    return 4;
  }
  if (bytes != sizeof(poll) || poll.Size != sizeof(poll) || poll.Version != MTK_BAT_POLL_DIAG_VERSION) {
    WriteStr("ERROR: Invalid poll diagnostic version or size.\r\n");
    return 4;
  }
  WriteStr("POLL_DIAG V="); WriteU32(poll.Version);
  WriteStr(" Ticks="); WriteU32(poll.Ticks);
  WriteStr(" Runs="); WriteU32(poll.Runs);
  WriteStr(" Updates="); WriteU32(poll.Updates);
  WriteStr(" NotifyBegin="); WriteU32(poll.NotifyBegin);
  WriteStr(" NotifyEnd="); WriteU32(poll.NotifyEnd);
  WriteStr(" Pending="); WriteU32(poll.Pending);
  WriteStr("\r\n");
  return 0;
}

void mainCRTStartup(void) {
  char cmdBuf[512];
  char *argv[8];
  const char *rawCmd = GetCommandLineA();
  int argc, i = 0;
  HANDLE h;
  DWORD bytes = 0;
  MTK_BAT_TELEMETRY tel;
  DWORD access = GENERIC_READ;
  BOOL gpuRails, pollDiag;

  while (rawCmd && rawCmd[i] && i < 511) { cmdBuf[i] = rawCmd[i]; i++; }
  cmdBuf[i] = 0;
  argc = SplitCmdLine(cmdBuf, argv, 8);

  gpuRails = argc == 2 && StrEq(argv[1], "--gpu-rails");
  pollDiag = argc == 2 && StrEq(argv[1], "--poll-diag");
  if (argc >= 2 && !gpuRails && !pollDiag) access |= GENERIC_WRITE;
  h = CreateFileW(MTK_BAT_DEVICE_PATH_WIN32, access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) {
    WriteStr("ERROR: Failed to open \\\\.\\Mtk6366Battery (err=");
    WriteU32(GetLastError());
    WriteStr("). Run as Administrator after installing Mtk6366Battery driver.\r\n");
    ExitProcess(1);
  }
  if (gpuRails || pollDiag) {
    DWORD result = gpuRails ? PrintGpuRails(h) : PrintPollDiag(h);
    CloseHandle(h);
    ExitProcess(result);
  }
  if (argc == 3 && StrEq(argv[1], "--set-gpu-rails")) {
    DWORD result = SetGpuRails(h, argv[2]);
    CloseHandle(h);
    ExitProcess(result);
  }

  if (argc >= 3 && StrEq(argv[1], "--policy")) {
    MTK_BAT_POLICY_REQUEST req;
    if (StrEq(argv[2], "auto")) req.PolicyMode = 0U;
    else if (StrEq(argv[2], "usb500")) req.PolicyMode = 1U;
    else if (StrEq(argv[2], "ac1500")) req.PolicyMode = 2U;
    else if (StrEq(argv[2], "ac2050")) req.PolicyMode = 3U;
    else if (StrEq(argv[2], "ac3000")) req.PolicyMode = 4U;
    else if (StrEq(argv[2], "off")) req.PolicyMode = 5U;
    else if (StrEq(argv[2], "readonly")) req.PolicyMode = 6U;
    else {
      WriteStr("Unknown policy. Use: auto|usb500|ac1500|ac2050|ac3000|off|readonly\r\n");
      CloseHandle(h);
      ExitProcess(2);
    }
    if (!DeviceIoControl(h, IOCTL_MTK_BAT_SET_CHARGER_POLICY, &req, sizeof(req), NULL, 0, &bytes, NULL)) {
      WriteStr("ERROR: SET_CHARGER_POLICY failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
      CloseHandle(h);
      ExitProcess(3);
    }
    WriteStr("Charger policy updated.\r\n");
  } else if (argc >= 2 && StrEq(argv[1], "--reanchor")) {
    if (!DeviceIoControl(h, IOCTL_MTK_BAT_REANCHOR_OCV, NULL, 0, NULL, 0, &bytes, NULL)) {
      WriteStr("ERROR: REANCHOR_OCV failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
      CloseHandle(h);
      ExitProcess(3);
    }
    WriteStr("SOC re-anchored from live IR-compensated OCV.\r\n");
  } else if (argc >= 3 && StrEq(argv[1], "--profile")) {
    MTK_BAT_PROFILE_REQUEST req;
    req.ProfileId = StrEq(argv[2], "0") ? 0U : 1U;
    if (!DeviceIoControl(h, IOCTL_MTK_BAT_SET_PROFILE_ID, &req, sizeof(req), NULL, 0, &bytes, NULL)) {
      WriteStr("ERROR: SET_PROFILE_ID failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
      CloseHandle(h);
      ExitProcess(3);
    }
    WriteStr("Battery profile updated.\r\n");
  }

  if (!DeviceIoControl(h, IOCTL_MTK_BAT_GET_TELEMETRY, NULL, 0, &tel, sizeof(tel), &bytes, NULL) ||
      bytes != sizeof(tel)) {
    WriteStr("ERROR: GET_TELEMETRY failed (err="); WriteU32(GetLastError()); WriteStr(")\r\n");
    CloseHandle(h);
    ExitProcess(4);
  }

  PrintTelemetry(&tel);
  CloseHandle(h);
  ExitProcess(0);
}
