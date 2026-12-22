/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * ARM64 Windows VM verifier (mtkbatvm.exe) for Mtk6366Sc89890hBat.sys (Vm build).
 * Verifies end-to-end inside a real ARM64 Windows kernel:
 *   1. Custom \\.\Mtk6366Battery IOCTL_MTK_BAT_GET_TELEMETRY & policy/reanchor IOCTLs
 *   2. Real Windows GetSystemPowerStatus() reporting live battery percentage from battc.sys
 *   3. Direct battc.sys IOCTL_BATTERY_QUERY_TAG / QUERY_INFORMATION / QUERY_STATUS
 */
#include <windows.h>
#include <initguid.h>
#include <poclass.h>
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

void mainCRTStartup(void) {
  HANDLE h;
  DWORD bytes = 0;
  MTK_BAT_TELEMETRY tel1, tel2;
  MTK_BAT_POLICY_REQUEST preq;
  SYSTEM_POWER_STATUS sps;
  ULONG tag = 0;
  BATTERY_QUERY_INFORMATION bqi;
  BATTERY_INFORMATION binfo;
  BATTERY_WAIT_STATUS bws;
  BATTERY_STATUS bstat;
  int attempt;
  int win_pct_ok = 0;

  WriteStr("MTK_BAT_VM_VERIFY_START\r\n");

  h = CreateFileW(MTK_BAT_DEVICE_PATH_WIN32, GENERIC_READ | GENERIC_WRITE,
                  FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                  FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) {
    WriteStr("FAIL: CreateFile \\\\.\\Mtk6366Battery err="); WriteU32(GetLastError()); WriteStr("\r\n");
    ExitProcess(1);
  }

  /* 1. Verify custom IOCTL_MTK_BAT_GET_TELEMETRY works alongside BatteryClassIoctl preprocess */
  if (!DeviceIoControl(h, IOCTL_MTK_BAT_GET_TELEMETRY, NULL, 0, &tel1, sizeof(tel1), &bytes, NULL) ||
      bytes != sizeof(tel1)) {
    WriteStr("FAIL: IOCTL_MTK_BAT_GET_TELEMETRY err="); WriteU32(GetLastError()); WriteStr("\r\n");
    CloseHandle(h);
    ExitProcess(2);
  }
  WriteStr("MTK_BAT_VM_TELEMETRY_OK soc="); WriteU32(tel1.SocPercent);
  WriteStr("% samples="); WriteU32(tel1.SampleCount);
  WriteStr(" mwh="); WriteU32(tel1.RemainingMwh); WriteStr("/"); WriteU32(tel1.FullChargedMwh);
  WriteStr(" vbat="); WriteU32(tel1.VoltageMv); WriteStr("\r\n");
  if (tel1.SocPercent == 0U || tel1.SocPercent > 100U || tel1.FullChargedMwh < 30000U) {
    WriteStr("FAIL: Telemetry out of expected range\r\n");
    CloseHandle(h);
    ExitProcess(3);
  }

  /* 2. Verify direct battc.sys standard IOCTL_BATTERY_* on the same FDO! */
  {
    ULONG wait = 0;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof(wait), &tag, sizeof(tag), &bytes, NULL) ||
        tag == BATTERY_TAG_INVALID) {
      WriteStr("FAIL: IOCTL_BATTERY_QUERY_TAG err="); WriteU32(GetLastError()); WriteStr("\r\n");
      CloseHandle(h);
      ExitProcess(4);
    }
    WriteStr("MTK_BAT_VM_BATTC_TAG_OK tag="); WriteU32(tag); WriteStr("\r\n");

    bqi.BatteryTag = tag;
    bqi.InformationLevel = BatteryInformation;
    bqi.AtRate = 0;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &bqi, sizeof(bqi), &binfo, sizeof(binfo), &bytes, NULL)) {
      WriteStr("FAIL: IOCTL_BATTERY_QUERY_INFORMATION err="); WriteU32(GetLastError()); WriteStr("\r\n");
      CloseHandle(h);
      ExitProcess(5);
    }
    WriteStr("MTK_BAT_VM_BATTC_INFO_OK full="); WriteU32(binfo.FullChargedCapacity);
    WriteStr(" design="); WriteU32(binfo.DesignedCapacity); WriteStr("\r\n");

    bws.BatteryTag = tag;
    bws.Timeout = 0;
    bws.PowerState = 0;
    bws.LowCapacity = 0;
    bws.HighCapacity = 0;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_STATUS, &bws, sizeof(bws), &bstat, sizeof(bstat), &bytes, NULL)) {
      WriteStr("FAIL: IOCTL_BATTERY_QUERY_STATUS err="); WriteU32(GetLastError()); WriteStr("\r\n");
      CloseHandle(h);
      ExitProcess(6);
    }
    WriteStr("MTK_BAT_VM_BATTC_STATUS_OK state="); WriteU32(bstat.PowerState);
    WriteStr(" cap="); WriteU32(bstat.Capacity);
    WriteStr(" mv="); WriteU32(bstat.Voltage); WriteStr("\r\n");
  }

  /* 3. Verify custom policy IOCTL + timer tick progression */
  preq.PolicyMode = 3U; /* AC2050 */
  if (!DeviceIoControl(h, IOCTL_MTK_BAT_SET_CHARGER_POLICY, &preq, sizeof(preq), NULL, 0, &bytes, NULL)) {
    WriteStr("FAIL: IOCTL_MTK_BAT_SET_CHARGER_POLICY err="); WriteU32(GetLastError()); WriteStr("\r\n");
    CloseHandle(h);
    ExitProcess(7);
  }
  Sleep(2500);
  if (!DeviceIoControl(h, IOCTL_MTK_BAT_GET_TELEMETRY, NULL, 0, &tel2, sizeof(tel2), &bytes, NULL) ||
      tel2.SampleCount <= tel1.SampleCount || tel2.ChargerPolicyMode != 3U) {
    WriteStr("FAIL: Timer progression or policy update check failed\r\n");
    CloseHandle(h);
    ExitProcess(8);
  }
  WriteStr("MTK_BAT_VM_TIMER_AND_POLICY_OK samples="); WriteU32(tel2.SampleCount); WriteStr("\r\n");

  /* 4. Verify Windows Power Manager GetSystemPowerStatus reports real battery percentage! */
  for (attempt = 0; attempt < 10; ++attempt) {
    if (GetSystemPowerStatus(&sps)) {
      WriteStr("WIN_POWER_STATUS ac="); WriteU32(sps.ACLineStatus);
      WriteStr(" flag="); WriteU32(sps.BatteryFlag);
      WriteStr(" pct="); WriteU32(sps.BatteryLifePercent); WriteStr("\r\n");
      if (sps.BatteryLifePercent <= 100U && (sps.BatteryFlag & 128U) == 0U) {
        win_pct_ok = 1;
        break;
      }
    }
    Sleep(1000);
  }
  if (!win_pct_ok) {
    WriteStr("FAIL: GetSystemPowerStatus did not expose battery percentage\r\n");
    CloseHandle(h);
    ExitProcess(9);
  }
  WriteStr("MTK_BAT_VM_WINDOWS_PERCENT_OK pct="); WriteU32(sps.BatteryLifePercent); WriteStr("%\r\n");

  /* Ignore estimator reanchor here so this test isolates polling lifetime. */
  {
    MTK_BAT_POLL_DIAG previous = {0};
    for (unsigned interval = 0; interval <= 3; ++interval) {
      MTK_BAT_POLL_DIAG current;
      if (interval != 0) Sleep(28000);
      if (!DeviceIoControl(h, IOCTL_MTK_BAT_GET_POLL_DIAG, NULL, 0, &current, sizeof(current), &bytes, NULL) ||
          bytes != sizeof(current) || current.Size != sizeof(current) ||
          current.Version != MTK_BAT_POLL_DIAG_VERSION || current.Pending > 1 ||
          (interval && (current.Ticks < previous.Ticks || current.Runs < previous.Runs ||
                        current.Updates < previous.Updates ||
                        current.Ticks - previous.Ticks < 10 ||
                        current.Runs - previous.Runs < 10 ||
                        current.Updates - previous.Updates < 10))) {
        WriteStr("FAIL: Periodic battery sampling stalled\r\n");
        CloseHandle(h);
        ExitProcess(11);
      }
      WriteStr("POLL ticks="); WriteU32(current.Ticks);
      WriteStr(" runs="); WriteU32(current.Runs);
      WriteStr(" updates="); WriteU32(current.Updates); WriteStr("\r\n");
      previous = current;
    }
  }
  WriteStr("MTK_BAT_VM_PERIODIC_POLL_OK\r\n");
  CloseHandle(h);
  ExitProcess(0);
}
