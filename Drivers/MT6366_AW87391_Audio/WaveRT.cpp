/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 PortCls WaveRT Miniport & Notification Stream (48 kHz 16-bit Stereo).
 */
#include "MtkAudioAdapter.h"

enum {
  MTK_AUD_WAVE_PIN_RENDER_HOST = 0,
  MTK_AUD_WAVE_PIN_RENDER_BRIDGE = 1,
  MTK_AUD_WAVE_PIN_CAPTURE_HOST = 2,
  MTK_AUD_WAVE_PIN_CAPTURE_BRIDGE = 3
};

/* ==================== Pin & Filter Descriptors ==================== */

static KSDATARANGE_AUDIO gWavePinDataRangesStream[] = {
  {
    {
      sizeof(KSDATARANGE_AUDIO),
      0,
      0,
      0,
      STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
      STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
      STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)
    },
    2,      /* MaximumChannels */
    16,     /* MinimumBitsPerSample */
    16,     /* MaximumBitsPerSample */
    48000,  /* MinimumSampleFrequency */
    48000   /* MaximumSampleFrequency */
  }
};

static PKSDATARANGE gWavePinDataRangePointersStream[] = {
  (PKSDATARANGE)&gWavePinDataRangesStream[0]
};

static KSDATARANGE gWavePinDataRangesBridge[] = {
  {
    sizeof(KSDATARANGE),
    0,
    0,
    0,
    STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
    STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
  }
};

static PKSDATARANGE gWavePinDataRangePointersBridge[] = {
  &gWavePinDataRangesBridge[0]
};

static PCPIN_DESCRIPTOR gWavePins[] = {
  /* Pin 0: Host render input */
  {
    1, 1, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gWavePinDataRangePointersStream), gWavePinDataRangePointersStream,
      KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_SINK,
      &KSCATEGORY_AUDIO,
      NULL,
      0
    }
  },
  /* Pin 1: Bridge output to Topology (Speakers) */
  {
    0, 0, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gWavePinDataRangePointersBridge), gWavePinDataRangePointersBridge,
      KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_NONE,
      &KSNODETYPE_SPEAKER,
      NULL,
      0
    }
  },
  /* Pin 2: Host capture output (Microphone) */
  {
    1, 1, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gWavePinDataRangePointersStream), gWavePinDataRangePointersStream,
      KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_SINK,
      &KSCATEGORY_AUDIO,
      NULL,
      0
    }
  },
  /* Pin 3: Bridge input from Topology (Microphone) */
  {
    0, 0, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gWavePinDataRangePointersBridge), gWavePinDataRangePointersBridge,
      KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_NONE,
      &KSNODETYPE_MICROPHONE,
      NULL,
      0
    }
  }
};

static PCNODE_DESCRIPTOR gWaveNodes[] = {
  {
    0,
    NULL,
    &KSNODETYPE_DAC,
    NULL
  },
  {
    0,
    NULL,
    &KSNODETYPE_ADC,
    NULL
  }
};

static PCCONNECTION_DESCRIPTOR gWaveConnections[] = {
  { PCFILTER_NODE, MTK_AUD_WAVE_PIN_RENDER_HOST,    0,             1 },
  { 0,             0,                               PCFILTER_NODE, MTK_AUD_WAVE_PIN_RENDER_BRIDGE },
  { PCFILTER_NODE, MTK_AUD_WAVE_PIN_CAPTURE_BRIDGE, 1,             1 },
  { 1,             0,                               PCFILTER_NODE, MTK_AUD_WAVE_PIN_CAPTURE_HOST }
};

static PCFILTER_DESCRIPTOR gWaveFilterDescriptor = {
  0,
  NULL,
  sizeof(PCPIN_DESCRIPTOR),
  ARRAYSIZE(gWavePins),
  gWavePins,
  sizeof(PCNODE_DESCRIPTOR),
  ARRAYSIZE(gWaveNodes),
  gWaveNodes,
  ARRAYSIZE(gWaveConnections),
  gWaveConnections,
  0,
  NULL
};

/* ==================== Format Validation Helper ==================== */

static BOOLEAN ValidatePcm48kStereoFormat(_In_ PKSDATAFORMAT DataFormat) {
  PWAVEFORMATEX wfx;
  if (!DataFormat) return FALSE;
  if (!IsEqualGUIDAligned(DataFormat->MajorFormat, KSDATAFORMAT_TYPE_AUDIO)) return FALSE;
  if (!IsEqualGUIDAligned(DataFormat->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) return FALSE;
  if (!IsEqualGUIDAligned(DataFormat->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)) return FALSE;
  if (DataFormat->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX)) return FALSE;

  wfx = &((PKSDATAFORMAT_WAVEFORMATEX)DataFormat)->WaveFormatEx;
  if (wfx->wFormatTag == WAVE_FORMAT_PCM) {
    /* ok */
  } else if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    if (DataFormat->FormatSize < sizeof(KSDATAFORMAT) + sizeof(WAVEFORMATEXTENSIBLE)) return FALSE;
    PWAVEFORMATEXTENSIBLE wfxe = (PWAVEFORMATEXTENSIBLE)wfx;
    if (!IsEqualGUIDAligned(wfxe->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) return FALSE;
  } else {
    return FALSE;
  }

  return (wfx->nChannels == 2 &&
          wfx->nSamplesPerSec == 48000 &&
          wfx->wBitsPerSample == 16 &&
          wfx->nBlockAlign == 4) ? TRUE : FALSE;
}

/* ==================== CMiniportWaveRTStream ==================== */

class CMiniportWaveRTStream : public IMiniportWaveRTStreamNotification, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  CMiniportWaveRTStream(PUNKNOWN UnknownOuter);
  virtual ~CMiniportWaveRTStream();

  NTSTATUS Init(_In_ CMtkAw87391AudioAdapter *Adapter, _In_ PPORTWAVERTSTREAM PortStream,
                _In_ BOOLEAN Capture, _In_ PKSDATAFORMAT DataFormat);

  /* IMiniportWaveRTStream */
  STDMETHODIMP_(NTSTATUS) SetFormat(_In_ PKSDATAFORMAT DataFormat);
  STDMETHODIMP_(NTSTATUS) SetState(_In_ KSSTATE State);
  STDMETHODIMP_(NTSTATUS) GetPosition(_Out_ PKSAUDIO_POSITION Position);
  STDMETHODIMP_(NTSTATUS) AllocateAudioBuffer(_In_ ULONG RequestedSize,
                                              _Out_ PMDL *AudioBufferMdl,
                                              _Out_ ULONG *ActualSize,
                                              _Out_ ULONG *OffsetFromFirstPage,
                                              _Out_ MEMORY_CACHING_TYPE *CacheType);
  STDMETHODIMP_(VOID) FreeAudioBuffer(_In_opt_ PMDL AudioBufferMdl, _In_ ULONG BufferSize);
  STDMETHODIMP_(VOID) GetHWLatency(_Out_ KSRTAUDIO_HWLATENCY *hwLatency);
  STDMETHODIMP_(NTSTATUS) GetPositionRegister(_Out_ KSRTAUDIO_HWREGISTER *Register);
  STDMETHODIMP_(NTSTATUS) GetClockRegister(_Out_ KSRTAUDIO_HWREGISTER *Register);

  /* IMiniportWaveRTStreamNotification */
  STDMETHODIMP_(NTSTATUS) AllocateBufferWithNotification(_In_ ULONG NotificationCount,
                                                         _In_ ULONG RequestedSize,
                                                         _Out_ PMDL *AudioBufferMdl,
                                                         _Out_ ULONG *ActualSize,
                                                         _Out_ ULONG *OffsetFromFirstPage,
                                                         _Out_ MEMORY_CACHING_TYPE *CacheType);
  STDMETHODIMP_(VOID) FreeBufferWithNotification(_In_ PMDL AudioBufferMdl, _In_ ULONG BufferSize);
  STDMETHODIMP_(NTSTATUS) RegisterNotificationEvent(_In_ PKEVENT NotificationEvent);
  STDMETHODIMP_(NTSTATUS) UnregisterNotificationEvent(_In_ PKEVENT NotificationEvent);

 private:
  CMtkAw87391AudioAdapter *m_Adapter;
  PPORTWAVERTSTREAM m_PortStream;
  PMDL              m_BufferMdl;
  PUCHAR            m_BufferVa;
  ULONG             m_BufferBytes;
  ULONG             m_NotifCount;
  BOOLEAN           m_Capture;
  KSSTATE           m_State;
};

CMiniportWaveRTStream::CMiniportWaveRTStream(PUNKNOWN UnknownOuter)
    : CUnknown(UnknownOuter),
      m_Adapter(NULL),
      m_PortStream(NULL),
      m_BufferMdl(NULL),
      m_BufferVa(NULL),
      m_BufferBytes(0),
      m_NotifCount(0),
      m_Capture(FALSE),
      m_State(KSSTATE_STOP) {}

CMiniportWaveRTStream::~CMiniportWaveRTStream() {
  if (m_Adapter) {
    if (m_Capture) m_Adapter->DetachCaptureStream();
    else m_Adapter->DetachStream();
  }
  if (m_BufferMdl) {
    FreeBufferWithNotification(m_BufferMdl, m_BufferBytes);
  }
  if (m_PortStream) {
    m_PortStream->Release();
    m_PortStream = NULL;
  }
  if (m_Adapter) {
    m_Adapter->Release();
    m_Adapter = NULL;
  }
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::NonDelegatingQueryInterface(
    _In_ REFIID Interface, _COM_Outptr_ PVOID *Object) {
  if (!Object) return STATUS_INVALID_PARAMETER;
  *Object = NULL;
  if (IsEqualGUIDAligned(Interface, IID_IUnknown)) {
    *Object = PVOID(PUNKNOWN(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStream)) {
    *Object = PVOID(PMINIPORTWAVERTSTREAM(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStreamNotification)) {
    *Object = PVOID(PMINIPORTWAVERTSTREAMNOTIFICATION(this));
  } else {
    return STATUS_INVALID_PARAMETER;
  }
  PUNKNOWN(*Object)->AddRef();
  return STATUS_SUCCESS;
}

NTSTATUS CMiniportWaveRTStream::Init(_In_ CMtkAw87391AudioAdapter *Adapter,
                                     _In_ PPORTWAVERTSTREAM PortStream,
                                     _In_ BOOLEAN Capture,
                                     _In_ PKSDATAFORMAT DataFormat) {
  if (!Adapter || !PortStream || !ValidatePcm48kStereoFormat(DataFormat)) {
    return STATUS_INVALID_PARAMETER;
  }
  m_Adapter = Adapter;
  m_Adapter->AddRef();
  m_PortStream = PortStream;
  m_PortStream->AddRef();
  m_Capture = Capture;
  m_State = KSSTATE_STOP;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::SetFormat(_In_ PKSDATAFORMAT DataFormat) {
  return ValidatePcm48kStereoFormat(DataFormat) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::SetState(_In_ KSSTATE State) {
  NTSTATUS st = STATUS_SUCCESS;
  if (!m_Adapter) return STATUS_INVALID_DEVICE_STATE;
  if (State == KSSTATE_RUN) {
    st = m_Capture ? m_Adapter->SetCaptureStreamRunning(TRUE) : m_Adapter->SetStreamRunning(TRUE);
  } else if (m_State == KSSTATE_RUN && (State == KSSTATE_PAUSE || State == KSSTATE_STOP || State == KSSTATE_ACQUIRE)) {
    st = m_Capture ? m_Adapter->SetCaptureStreamRunning(FALSE) : m_Adapter->SetStreamRunning(FALSE);
  }
  if (NT_SUCCESS(st)) m_State = State;
  return st;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetPosition(_Out_ PKSAUDIO_POSITION Position) {
  if (!Position) return STATUS_INVALID_PARAMETER;
  if (!m_Adapter) {
    Position->PlayOffset = 0;
    Position->WriteOffset = 0;
    return STATUS_SUCCESS;
  }
  if (m_Capture) {
    m_Adapter->QueryCaptureStreamPosition(&Position->PlayOffset, &Position->WriteOffset);
  } else {
    m_Adapter->QueryStreamPosition(&Position->PlayOffset, &Position->WriteOffset);
  }
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::AllocateBufferWithNotification(
    _In_ ULONG NotificationCount,
    _In_ ULONG RequestedSize,
    _Out_ PMDL *AudioBufferMdl,
    _Out_ ULONG *ActualSize,
    _Out_ ULONG *OffsetFromFirstPage,
    _Out_ MEMORY_CACHING_TYPE *CacheType) {
  ULONG notif = NotificationCount;
  ULONG align, actual, maxSz;
  PHYSICAL_ADDRESS highAddr;
  PMDL mdl;
  PUCHAR va;
  NTSTATUS st;

  if (!AudioBufferMdl || !ActualSize || !OffsetFromFirstPage || !CacheType || !m_PortStream || !m_Adapter) {
    return STATUS_INVALID_PARAMETER;
  }
  if (notif > 8u) notif = 8u;

  align = 64u * ((notif > 0u) ? notif : 1u);
  maxSz = ((m_Capture ? MTK_AUD_UL_SRAM_MAX : MTK_AUD_DL_SRAM_MAX) / align) * align;
  actual = ((RequestedSize + align - 1u) / align) * align;
  if (actual < 1920u) actual = ((1920u + align - 1u) / align) * align;
  if (actual > maxSz) actual = maxSz;
  if (actual < align) actual = align;

  highAddr.QuadPart = 0xFFFFFFFFULL;
  mdl = m_PortStream->AllocatePagesForMdl(highAddr, actual);
  if (!mdl) return STATUS_INSUFFICIENT_RESOURCES;

  va = (PUCHAR)m_PortStream->MapAllocatedPages(mdl, MmCached);
  if (!va) {
    m_PortStream->FreePagesFromMdl(mdl);
    return STATUS_INSUFFICIENT_RESOURCES;
  }
  RtlZeroMemory(va, actual);

  st = m_Capture ? m_Adapter->AttachCaptureStream(va, actual, notif, 48000u)
                 : m_Adapter->AttachStream(va, actual, notif, 48000u);
  if (!NT_SUCCESS(st)) {
    m_PortStream->UnmapAllocatedPages(va, mdl);
    m_PortStream->FreePagesFromMdl(mdl);
    return st;
  }

  m_BufferMdl = mdl;
  m_BufferVa = va;
  m_BufferBytes = actual;
  m_NotifCount = notif;

  *AudioBufferMdl = mdl;
  *ActualSize = actual;
  *OffsetFromFirstPage = 0;
  *CacheType = MmCached;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::FreeBufferWithNotification(
    _In_ PMDL AudioBufferMdl, _In_ ULONG BufferSize) {
  UNREFERENCED_PARAMETER(BufferSize);
  if (m_Adapter) {
    if (m_Capture) m_Adapter->DetachCaptureStream();
    else m_Adapter->DetachStream();
  }
  if (AudioBufferMdl && m_PortStream) {
    if (m_BufferVa && AudioBufferMdl == m_BufferMdl) {
      m_PortStream->UnmapAllocatedPages(m_BufferVa, AudioBufferMdl);
      m_BufferVa = NULL;
    }
    m_PortStream->FreePagesFromMdl(AudioBufferMdl);
  }
  if (AudioBufferMdl == m_BufferMdl) {
    m_BufferMdl = NULL;
    m_BufferBytes = 0;
    m_NotifCount = 0;
  }
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::AllocateAudioBuffer(
    _In_ ULONG RequestedSize,
    _Out_ PMDL *AudioBufferMdl,
    _Out_ ULONG *ActualSize,
    _Out_ ULONG *OffsetFromFirstPage,
    _Out_ MEMORY_CACHING_TYPE *CacheType) {
  return AllocateBufferWithNotification(0u, RequestedSize, AudioBufferMdl, ActualSize,
                                        OffsetFromFirstPage, CacheType);
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::FreeAudioBuffer(
    _In_opt_ PMDL AudioBufferMdl, _In_ ULONG BufferSize) {
  if (AudioBufferMdl) {
    FreeBufferWithNotification(AudioBufferMdl, BufferSize);
  }
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::GetHWLatency(_Out_ KSRTAUDIO_HWLATENCY *hwLatency) {
  if (!hwLatency) return;
  hwLatency->FifoSize = 256u;
  hwLatency->ChipsetDelay = 10u;
  hwLatency->CodecDelay = 20u;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetPositionRegister(_Out_ KSRTAUDIO_HWREGISTER *Register) {
  UNREFERENCED_PARAMETER(Register);
  return STATUS_NOT_SUPPORTED;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetClockRegister(_Out_ KSRTAUDIO_HWREGISTER *Register) {
  UNREFERENCED_PARAMETER(Register);
  return STATUS_NOT_SUPPORTED;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::RegisterNotificationEvent(_In_ PKEVENT NotificationEvent) {
  if (!m_Adapter) return STATUS_INVALID_DEVICE_STATE;
  return m_Capture ? m_Adapter->RegisterCaptureNotifEvent(NotificationEvent)
                   : m_Adapter->RegisterNotifEvent(NotificationEvent);
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::UnregisterNotificationEvent(_In_ PKEVENT NotificationEvent) {
  if (!m_Adapter) return STATUS_INVALID_DEVICE_STATE;
  return m_Capture ? m_Adapter->UnregisterCaptureNotifEvent(NotificationEvent)
                   : m_Adapter->UnregisterNotifEvent(NotificationEvent);
}

/* ==================== CMiniportWaveRT ==================== */

class CMiniportWaveRT : public IMiniportWaveRT, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  CMiniportWaveRT(PUNKNOWN UnknownOuter, CMtkAw87391AudioAdapter *Adapter);
  virtual ~CMiniportWaveRT();

  /* IMiniport */
  STDMETHODIMP_(NTSTATUS) GetDescription(_Out_ PPCFILTER_DESCRIPTOR *Description);
  STDMETHODIMP_(NTSTATUS) DataRangeIntersection(_In_ ULONG PinId,
                                                _In_ PKSDATARANGE DataRange,
                                                _In_ PKSDATARANGE MatchingDataRange,
                                                _In_ ULONG OutputBufferLength,
                                                _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat,
                                                _Out_ PULONG ResultantFormatLength);

  /* IMiniportWaveRT */
  STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter,
                               _In_ PRESOURCELIST ResourceList,
                               _In_ PPORTWAVERT Port);
  STDMETHODIMP_(NTSTATUS) NewStream(_Out_ PMINIPORTWAVERTSTREAM *Stream,
                                    _In_ PPORTWAVERTSTREAM PortStream,
                                    _In_ ULONG Pin,
                                    _In_ BOOLEAN Capture,
                                    _In_ PKSDATAFORMAT DataFormat);
  STDMETHODIMP_(NTSTATUS) GetDeviceDescription(_Out_ PDEVICE_DESCRIPTION DeviceDescription);

 private:
  CMtkAw87391AudioAdapter *m_Adapter;
  PPORTWAVERT       m_Port;
};

CMiniportWaveRT::CMiniportWaveRT(PUNKNOWN UnknownOuter, CMtkAw87391AudioAdapter *Adapter)
    : CUnknown(UnknownOuter), m_Adapter(Adapter), m_Port(NULL) {
  if (m_Adapter) m_Adapter->AddRef();
}

CMiniportWaveRT::~CMiniportWaveRT() {
  if (m_Port) {
    m_Port->Release();
    m_Port = NULL;
  }
  if (m_Adapter) {
    m_Adapter->Release();
    m_Adapter = NULL;
  }
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::NonDelegatingQueryInterface(
    _In_ REFIID Interface, _COM_Outptr_ PVOID *Object) {
  if (!Object) return STATUS_INVALID_PARAMETER;
  *Object = NULL;
  if (IsEqualGUIDAligned(Interface, IID_IUnknown)) {
    *Object = PVOID(PUNKNOWN(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IMiniport)) {
    *Object = PVOID(PMINIPORT(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IMiniportWaveRT)) {
    *Object = PVOID(PMINIPORTWAVERT(this));
  } else {
    return STATUS_INVALID_PARAMETER;
  }
  PUNKNOWN(*Object)->AddRef();
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::GetDescription(_Out_ PPCFILTER_DESCRIPTOR *Description) {
  if (!Description) return STATUS_INVALID_PARAMETER;
  *Description = &gWaveFilterDescriptor;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::DataRangeIntersection(
    _In_ ULONG PinId,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG OutputBufferLength,
    _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat,
    _Out_ PULONG ResultantFormatLength) {
  UNREFERENCED_PARAMETER(MatchingDataRange);
  if ((PinId != MTK_AUD_WAVE_PIN_RENDER_HOST && PinId != MTK_AUD_WAVE_PIN_CAPTURE_HOST) ||
      !DataRange || !ResultantFormatLength) {
    return STATUS_NO_MATCH;
  }
  if (!IsEqualGUIDAligned(DataRange->MajorFormat, KSDATAFORMAT_TYPE_AUDIO)) return STATUS_NO_MATCH;
  if (!IsEqualGUIDAligned(DataRange->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) &&
      !IsEqualGUIDAligned(DataRange->SubFormat, KSDATAFORMAT_SUBTYPE_WILDCARD)) {
    return STATUS_NO_MATCH;
  }

  *ResultantFormatLength = sizeof(KSDATAFORMAT_WAVEFORMATEX);
  if (OutputBufferLength == 0) return STATUS_BUFFER_OVERFLOW;
  if (OutputBufferLength < sizeof(KSDATAFORMAT_WAVEFORMATEX) || !ResultantFormat) {
    return STATUS_BUFFER_TOO_SMALL;
  }

  PKSDATAFORMAT_WAVEFORMATEX fmt = (PKSDATAFORMAT_WAVEFORMATEX)ResultantFormat;
  RtlZeroMemory(fmt, sizeof(*fmt));
  fmt->DataFormat.FormatSize = sizeof(KSDATAFORMAT_WAVEFORMATEX);
  fmt->DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
  fmt->DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
  fmt->DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
  fmt->DataFormat.SampleSize = 4;
  fmt->WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
  fmt->WaveFormatEx.nChannels = 2;
  fmt->WaveFormatEx.nSamplesPerSec = 48000;
  fmt->WaveFormatEx.wBitsPerSample = 16;
  fmt->WaveFormatEx.nBlockAlign = 4;
  fmt->WaveFormatEx.nAvgBytesPerSec = 48000 * 4;
  fmt->WaveFormatEx.cbSize = 0;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::Init(_In_ PUNKNOWN UnknownAdapter,
                                              _In_ PRESOURCELIST ResourceList,
                                              _In_ PPORTWAVERT Port) {
  UNREFERENCED_PARAMETER(UnknownAdapter);
  UNREFERENCED_PARAMETER(ResourceList);
  if (!Port) return STATUS_INVALID_PARAMETER;
  m_Port = Port;
  m_Port->AddRef();
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::NewStream(_Out_ PMINIPORTWAVERTSTREAM *Stream,
                                                   _In_ PPORTWAVERTSTREAM PortStream,
                                                   _In_ ULONG Pin,
                                                   _In_ BOOLEAN Capture,
                                                   _In_ PKSDATAFORMAT DataFormat) {
  if (!Stream || !PortStream) return STATUS_INVALID_PARAMETER;
  if ((!Capture && Pin != MTK_AUD_WAVE_PIN_RENDER_HOST) ||
      (Capture && Pin != MTK_AUD_WAVE_PIN_CAPTURE_HOST)) {
    return STATUS_INVALID_PARAMETER;
  }
  *Stream = NULL;

  CMiniportWaveRTStream *s = new (NonPagedPoolNx, MTK_AUDIO_POOL_TAG) CMiniportWaveRTStream(NULL);
  if (!s) return STATUS_INSUFFICIENT_RESOURCES;
  s->AddRef();

  NTSTATUS st = s->Init(m_Adapter, PortStream, Capture, DataFormat);
  if (!NT_SUCCESS(st)) {
    s->Release();
    return st;
  }

  *Stream = PMINIPORTWAVERTSTREAM(s);
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::GetDeviceDescription(_Out_ PDEVICE_DESCRIPTION DeviceDescription) {
  if (!DeviceDescription) return STATUS_INVALID_PARAMETER;
  RtlZeroMemory(DeviceDescription, sizeof(*DeviceDescription));
  DeviceDescription->Version = DEVICE_DESCRIPTION_VERSION2;
  DeviceDescription->Master = TRUE;
  DeviceDescription->ScatterGather = TRUE;
  DeviceDescription->Dma32BitAddresses = TRUE;
  DeviceDescription->Dma64BitAddresses = FALSE;
  DeviceDescription->InterfaceType = Internal;
  DeviceDescription->MaximumLength = MTK_AUD_SRAM_SIZE;
  return STATUS_SUCCESS;
}

NTSTATUS CreateMiniportWaveRT(_Out_ PUNKNOWN *Unknown, _In_opt_ PUNKNOWN UnknownOuter,
                              _In_ POOL_TYPE PoolType, _In_ CMtkAw87391AudioAdapter *Adapter) {
  if (!Unknown || !Adapter) return STATUS_INVALID_PARAMETER;
  CMiniportWaveRT *m = new (PoolType, MTK_AUDIO_POOL_TAG) CMiniportWaveRT(UnknownOuter, Adapter);
  if (!m) return STATUS_INSUFFICIENT_RESOURCES;
  *Unknown = PUNKNOWN(PMINIPORTWAVERT(m));
  (*Unknown)->AddRef();
  return STATUS_SUCCESS;
}
