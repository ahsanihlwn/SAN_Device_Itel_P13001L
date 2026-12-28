/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 Audio Adapter Hardware & Stream Coordinator (PortCls ARM64).
 */
#ifndef MTK_AUDIO_ADAPTER_H_
#define MTK_AUDIO_ADAPTER_H_

#define _NEW_DELETE_OPERATORS_
#include <ntddk.h>
#include <aux_klib.h>
#include <portcls.h>
#include <stdunk.h>
#include <ks.h>
#include <ksmedia.h>

extern "C" {
#include "MtkAudioCore.h"
#include "MtkAudioIoctl.h"
#include "MtkBatteryIoctl.h"
}

#define MTK_AUDIO_POOL_TAG 'duAM'
#define MTK_AUD_MAX_NOTIF_EVENTS 8U

/* Non-executable pool C++ operators for PortCls COM classes
 * (single-arg operator delete(void*) is provided by WDK stdunk.lib). */
PVOID __cdecl operator new(size_t size, POOL_TYPE poolType);
PVOID __cdecl operator new(size_t size, POOL_TYPE poolType, ULONG tag);
VOID __cdecl operator delete(PVOID ptr, ULONG tag);
VOID __cdecl operator delete(PVOID ptr, size_t size);

class CMtkAw87391AudioAdapter : public IAdapterPowerManagement, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  CMtkAw87391AudioAdapter(PUNKNOWN UnknownOuter);
  virtual ~CMtkAw87391AudioAdapter();

  /* IAdapterPowerManagement */
  STDMETHODIMP_(void) PowerChangeState(_In_ POWER_STATE NewState);
  STDMETHODIMP_(NTSTATUS) QueryPowerChangeState(_In_ POWER_STATE NewStateQuery);
  STDMETHODIMP_(NTSTATUS) QueryDeviceCapabilities(_Inout_updates_bytes_(sizeof(DEVICE_CAPABILITIES)) PDEVICE_CAPABILITIES PowerDeviceCaps);

  /* Lifecycle */
  NTSTATUS StartHardware(_In_ PDEVICE_OBJECT DeviceObject, _In_ PRESOURCELIST ResourceList);
  VOID StopHardware();

  /* Playback stream coordination (called by CMiniportWaveRTStream) */
  NTSTATUS AttachStream(_In_ PUCHAR WaveBufVa, _In_ ULONG BufBytes, _In_ ULONG NotifCount, _In_ ULONG SampleRate);
  VOID DetachStream();
  NTSTATUS SetStreamRunning(_In_ BOOLEAN Running);
  NTSTATUS RegisterNotifEvent(_In_ PKEVENT Event);
  NTSTATUS UnregisterNotifEvent(_In_ PKEVENT Event);
  VOID QueryStreamPosition(_Out_ ULONGLONG *PlayOffset, _Out_ ULONGLONG *WriteOffset);

  /* Capture stream coordination (VUL12 + MT6366 Dual AMIC, SRAM 0x8000..0xBFFF) */
  NTSTATUS AttachCaptureStream(_In_ PUCHAR WaveBufVa, _In_ ULONG BufBytes, _In_ ULONG NotifCount, _In_ ULONG SampleRate);
  VOID DetachCaptureStream();
  NTSTATUS SetCaptureStreamRunning(_In_ BOOLEAN Running);
  NTSTATUS RegisterCaptureNotifEvent(_In_ PKEVENT Event);
  NTSTATUS UnregisterCaptureNotifEvent(_In_ PKEVENT Event);
  VOID QueryCaptureStreamPosition(_Out_ ULONGLONG *PlayOffset, _Out_ ULONGLONG *WriteOffset);

  /* Speaker & Microphone Volume / Mute (called by CMiniportTopology & IOCTL) */
  VOID SetVolumeDb(_In_ int32_t DbFixed);
  int32_t GetVolumeDb() const { return m_VolumeDbFixed; }
  VOID SetMute(_In_ BOOLEAN Muted);
  BOOLEAN GetMute() const { return m_Muted ? TRUE : FALSE; }
  VOID SetMicVolumeDb(_In_ int32_t DbFixed);
  int32_t GetMicVolumeDb() const { return m_MicVolumeDbFixed; }
  VOID SetMicMute(_In_ BOOLEAN Muted);
  BOOLEAN GetMicMute() const { return m_MicMuted ? TRUE : FALSE; }

  /* Diagnostics & KernelMode I2C6 AW35615 proxy (called by \Device\MtkAw87391AudioCtl) */
  VOID FillTelemetry(_Out_ MTK_AUD_TELEMETRY *Out);
  NTSTATUS SetSineGen(_In_ BOOLEAN Enable);
  NTSTATUS RunMicHardwareTest(_In_ const MTK_AUD_MIC_TEST_REQ *Req, _Out_ MTK_AUD_MIC_TEST_RESP *Resp);
  NTSTATUS TransferAw35615I2c6(_In_ const MTK_AUD_AW35615_REQ *Req, _Out_ MTK_AUD_AW35615_RESP *Resp);

  /* Low-level AudioCore callbacks */
  uint32_t MmioRead32(MTK_AUDIO_REGION r, uint32_t off);
  void MmioWrite32(MTK_AUDIO_REGION r, uint32_t off, uint32_t val);
  uint16_t MmioRead16(MTK_AUDIO_REGION r, uint32_t off);
  void MmioWrite16(MTK_AUDIO_REGION r, uint32_t off, uint16_t val);
  uint8_t MmioRead8(MTK_AUDIO_REGION r, uint32_t off);
  void MmioWrite8(MTK_AUDIO_REGION r, uint32_t off, uint8_t val);
  int PmicRead16(uint16_t reg, uint16_t *out);
  int PmicWrite16(uint16_t reg, uint16_t val);
  void DelayUs(uint32_t us);

  /* ISR & DPC */
  BOOLEAN OnInterrupt();
  VOID OnIrqDpc();

 private:
  BOOLEAN ConnectBatteryProxyLocked();
  VOID DisconnectBatteryProxyLocked();
  int PmicIoctlLocked(uint16_t reg, uint16_t inVal, uint8_t isWrite, uint16_t *outVal);
  PUCHAR RegisterVa(MTK_AUDIO_REGION r, ULONG Offset, ULONG Width) const;

  enum { PllTunerEnable, PllTuners, PllRegisters, PllWindowCount };
  static constexpr struct {
    ULONG Offset;
    ULONG Length;
  } PllWindows[PllWindowCount] = {
    {MTK_AUD_APMIXED_AP_PLL_CON3, 4u},
    {MTK_AUD_APMIXED_APLL1_TUNER_CON0, 8u},
    {MTK_AUD_APMIXED_APLL1_CON0, MTK_AUD_APMIXED_APLL2_CON4 - MTK_AUD_APMIXED_APLL1_CON0 + 4u}
  };

  PDEVICE_OBJECT m_DeviceObject;
  BOOLEAN        m_Started;
  DEVICE_POWER_STATE m_PowerState;
  volatile LONG  m_AudioClocksActive;

  /* Mapped MMIO windows (strictly SANI0008 disjoint resources) */
  PUCHAR m_AfeVa;
  PUCHAR m_SramVa;
  PUCHAR m_TopckgenVa;
  PUCHAR m_ApmixedVa[PllWindowCount];
  PUCHAR m_I2c6Va;
  PUCHAR m_ImpcVa;

  /* Hardware interrupt & DPC */
  PKINTERRUPT m_Interrupt;
  KDPC        m_IrqDpc;

  /* Battery PWRAP proxy handle (\DosDevices\Mtk6366Battery) */
  PFILE_OBJECT   m_BatFile;
  PDEVICE_OBJECT m_BatDev;

  /* Locks: m_HwMutex (PASSIVE_LEVEL hardware/PMIC/I2C6), m_StreamLock (DISPATCH_LEVEL DPC/position) */
  KMUTEX     m_HwMutex;
  KSPIN_LOCK m_StreamLock;

  MTK_AUDIO_OPS   m_Ops;
  MTK_AUDIO_STATE m_State;

  /* Active playback stream state (protected by m_StreamLock) */
  PUCHAR    m_WaveBufVa;
  ULONG     m_WaveBufBytes;
  ULONG     m_NotifCount;
  ULONG     m_SampleRate;
  ULONG     m_PeriodFrames;
  BOOLEAN   m_StreamAttached;
  BOOLEAN   m_StreamRunning;
  BOOLEAN   m_SineGenActive;
  ULONG     m_LastHwPos;
  ULONG     m_LastNotifChunk;
  ULONGLONG m_TotalPlayBytes;
  volatile LONG m_IrqCount;
  volatile LONG m_DpcCount;
  volatile LONG m_NotifFiredCount;

  PKEVENT   m_NotifEvents[MTK_AUD_MAX_NOTIF_EVENTS];

  /* Active capture stream state (protected by m_StreamLock) */
  PUCHAR    m_CapWaveBufVa;
  ULONG     m_CapWaveBufBytes;
  ULONG     m_CapNotifCount;
  ULONG     m_CapSampleRate;
  ULONG     m_CapPeriodFrames;
  BOOLEAN   m_CapStreamAttached;
  BOOLEAN   m_CapStreamRunning;
  ULONG     m_CapLastHwPos;
  ULONG     m_CapLastNotifChunk;
  ULONGLONG m_TotalCapBytes;
  volatile LONG m_UlIrqCount;
  volatile LONG m_CapNotifFiredCount;
  PKEVENT   m_CapNotifEvents[MTK_AUD_MAX_NOTIF_EVENTS];

  /* Master & Microphone volume / mute (atomic-readable in DPC) */
  volatile LONG m_VolumeDbFixed;
  volatile LONG m_GainQ15;
  volatile LONG m_Muted;
  volatile LONG m_MicVolumeDbFixed;
  volatile LONG m_MicGainQ15;
  volatile LONG m_MicMuted;
  volatile LONG m_MicPgaGainIdx;
  VOID DrainCaptureSramLocked();
};

/* Global adapter pointer for diagnostic control device */
extern CMtkAw87391AudioAdapter *gMtkAw87391AudioAdapter;
extern KSPIN_LOCK gMtkAw87391AudioGlobalLock;

/* Subdevice factory functions */
NTSTATUS CreateMiniportWaveRT(_Out_ PUNKNOWN *Unknown, _In_opt_ PUNKNOWN UnknownOuter,
                              _In_ POOL_TYPE PoolType, _In_ CMtkAw87391AudioAdapter *Adapter);
NTSTATUS CreateMiniportTopology(_Out_ PUNKNOWN *Unknown, _In_opt_ PUNKNOWN UnknownOuter,
                                _In_ POOL_TYPE PoolType, _In_ CMtkAw87391AudioAdapter *Adapter);

#endif /* MTK_AUDIO_ADAPTER_H_ */
