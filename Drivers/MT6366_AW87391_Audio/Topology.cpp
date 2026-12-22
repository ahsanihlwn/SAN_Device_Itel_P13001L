/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 PortCls Topology Miniport (Master Volume, Mute, Internal Quad Speakers Jack).
 */
#include "MtkAudioAdapter.h"

enum {
  MTK_AUD_TOPO_PIN_BRIDGE_IN = 0,
  MTK_AUD_TOPO_PIN_SPEAKER_OUT = 1,
  MTK_AUD_TOPO_PIN_MIC_IN = 2,
  MTK_AUD_TOPO_PIN_CAPTURE_BRIDGE_OUT = 3
};

enum {
  MTK_AUD_TOPO_NODE_VOLUME = 0,
  MTK_AUD_TOPO_NODE_MUTE = 1,
  MTK_AUD_TOPO_NODE_MIC_VOLUME = 2,
  MTK_AUD_TOPO_NODE_MIC_MUTE = 3
};

static NTSTATUS TopoPropertyVolume(_In_ PPCPROPERTY_REQUEST PropertyRequest);
static NTSTATUS TopoPropertyMute(_In_ PPCPROPERTY_REQUEST PropertyRequest);
static NTSTATUS TopoPropertyJackDesc(_In_ PPCPROPERTY_REQUEST PropertyRequest);

static KSDATARANGE gTopoPinDataRanges[] = {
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

static PKSDATARANGE gTopoPinDataRangePointers[] = {
  &gTopoPinDataRanges[0]
};

static PCPROPERTY_ITEM gTopoVolumeProperties[] = {
  {
    &KSPROPSETID_Audio,
    KSPROPERTY_AUDIO_VOLUMELEVEL,
    KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT,
    TopoPropertyVolume
  }
};

static PCAUTOMATION_TABLE gTopoVolumeAutomation = {
  sizeof(PCPROPERTY_ITEM),
  ARRAYSIZE(gTopoVolumeProperties),
  gTopoVolumeProperties,
  0, 0, NULL,
  0, 0, NULL,
  0
};

static PCPROPERTY_ITEM gTopoMuteProperties[] = {
  {
    &KSPROPSETID_Audio,
    KSPROPERTY_AUDIO_MUTE,
    KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT,
    TopoPropertyMute
  }
};

static PCAUTOMATION_TABLE gTopoMuteAutomation = {
  sizeof(PCPROPERTY_ITEM),
  ARRAYSIZE(gTopoMuteProperties),
  gTopoMuteProperties,
  0, 0, NULL,
  0, 0, NULL,
  0
};

static PCPROPERTY_ITEM gTopoFilterProperties[] = {
  {
    &KSPROPSETID_Jack,
    KSPROPERTY_JACK_DESCRIPTION,
    KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT,
    TopoPropertyJackDesc
  },
  {
    &KSPROPSETID_Jack,
    KSPROPERTY_JACK_DESCRIPTION2,
    KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT,
    TopoPropertyJackDesc
  }
};

static PCAUTOMATION_TABLE gTopoFilterAutomation = {
  sizeof(PCPROPERTY_ITEM),
  ARRAYSIZE(gTopoFilterProperties),
  gTopoFilterProperties,
  0, 0, NULL,
  0, 0, NULL,
  0
};

static PCPIN_DESCRIPTOR gTopoPins[] = {
  /* Pin 0: Bridge input from WaveRT */
  {
    0, 0, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gTopoPinDataRangePointers), gTopoPinDataRangePointers,
      KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_NONE,
      &KSCATEGORY_AUDIO,
      NULL,
      0
    }
  },
  /* Pin 1: Built-in Quad Speakers physical output */
  {
    0, 0, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gTopoPinDataRangePointers), gTopoPinDataRangePointers,
      KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_NONE,
      &KSNODETYPE_SPEAKER,
      NULL,
      0
    }
  },
  /* Pin 2: Built-in Dual Analog MEMS Microphone physical input */
  {
    0, 0, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gTopoPinDataRangePointers), gTopoPinDataRangePointers,
      KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_NONE,
      &KSNODETYPE_MICROPHONE,
      NULL,
      0
    }
  },
  /* Pin 3: Capture bridge output to WaveRT */
  {
    0, 0, 0,
    NULL,
    {
      0, NULL,
      0, NULL,
      ARRAYSIZE(gTopoPinDataRangePointers), gTopoPinDataRangePointers,
      KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_NONE,
      &KSCATEGORY_AUDIO,
      NULL,
      0
    }
  }
};

static PCNODE_DESCRIPTOR gTopoNodes[] = {
  {
    0,
    &gTopoVolumeAutomation,
    &KSNODETYPE_VOLUME,
    NULL
  },
  {
    0,
    &gTopoMuteAutomation,
    &KSNODETYPE_MUTE,
    NULL
  },
  {
    0,
    &gTopoVolumeAutomation,
    &KSNODETYPE_VOLUME,
    NULL
  },
  {
    0,
    &gTopoMuteAutomation,
    &KSNODETYPE_MUTE,
    NULL
  }
};

static PCCONNECTION_DESCRIPTOR gTopoConnections[] = {
  { PCFILTER_NODE,              MTK_AUD_TOPO_PIN_BRIDGE_IN,     MTK_AUD_TOPO_NODE_VOLUME,     1 },
  { MTK_AUD_TOPO_NODE_VOLUME,   0,                              MTK_AUD_TOPO_NODE_MUTE,       1 },
  { MTK_AUD_TOPO_NODE_MUTE,     0,                              PCFILTER_NODE,                MTK_AUD_TOPO_PIN_SPEAKER_OUT },
  { PCFILTER_NODE,              MTK_AUD_TOPO_PIN_MIC_IN,        MTK_AUD_TOPO_NODE_MIC_VOLUME, 1 },
  { MTK_AUD_TOPO_NODE_MIC_VOLUME, 0,                            MTK_AUD_TOPO_NODE_MIC_MUTE,   1 },
  { MTK_AUD_TOPO_NODE_MIC_MUTE, 0,                              PCFILTER_NODE,                MTK_AUD_TOPO_PIN_CAPTURE_BRIDGE_OUT }
};

static PCFILTER_DESCRIPTOR gTopoFilterDescriptor = {
  0,
  &gTopoFilterAutomation,
  sizeof(PCPIN_DESCRIPTOR),
  ARRAYSIZE(gTopoPins),
  gTopoPins,
  sizeof(PCNODE_DESCRIPTOR),
  ARRAYSIZE(gTopoNodes),
  gTopoNodes,
  ARRAYSIZE(gTopoConnections),
  gTopoConnections,
  0,
  NULL
};

/* ==================== CMiniportTopology ==================== */

class CMiniportTopology : public IMiniportTopology, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  CMiniportTopology(PUNKNOWN UnknownOuter, CMtkAw87391AudioAdapter *Adapter);
  virtual ~CMiniportTopology();

  CMtkAw87391AudioAdapter *Adapter() const { return m_Adapter; }

  STDMETHODIMP_(NTSTATUS) GetDescription(_Out_ PPCFILTER_DESCRIPTOR *Description);
  STDMETHODIMP_(NTSTATUS) DataRangeIntersection(_In_ ULONG PinId,
                                                _In_ PKSDATARANGE DataRange,
                                                _In_ PKSDATARANGE MatchingDataRange,
                                                _In_ ULONG OutputBufferLength,
                                                _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat,
                                                _Out_ PULONG ResultantFormatLength);
  STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter,
                               _In_ PRESOURCELIST ResourceList,
                               _In_ PPORTTOPOLOGY Port);

 private:
  CMtkAw87391AudioAdapter *m_Adapter;
  PPORTTOPOLOGY     m_Port;
};

CMiniportTopology::CMiniportTopology(PUNKNOWN UnknownOuter, CMtkAw87391AudioAdapter *Adapter)
    : CUnknown(UnknownOuter), m_Adapter(Adapter), m_Port(NULL) {
  if (m_Adapter) m_Adapter->AddRef();
}

CMiniportTopology::~CMiniportTopology() {
  if (m_Port) {
    m_Port->Release();
    m_Port = NULL;
  }
  if (m_Adapter) {
    m_Adapter->Release();
    m_Adapter = NULL;
  }
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::NonDelegatingQueryInterface(
    _In_ REFIID Interface, _COM_Outptr_ PVOID *Object) {
  if (!Object) return STATUS_INVALID_PARAMETER;
  *Object = NULL;
  if (IsEqualGUIDAligned(Interface, IID_IUnknown)) {
    *Object = PVOID(PUNKNOWN(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IMiniport)) {
    *Object = PVOID(PMINIPORT(this));
  } else if (IsEqualGUIDAligned(Interface, IID_IMiniportTopology)) {
    *Object = PVOID(PMINIPORTTOPOLOGY(this));
  } else {
    return STATUS_INVALID_PARAMETER;
  }
  PUNKNOWN(*Object)->AddRef();
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::GetDescription(_Out_ PPCFILTER_DESCRIPTOR *Description) {
  if (!Description) return STATUS_INVALID_PARAMETER;
  *Description = &gTopoFilterDescriptor;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::DataRangeIntersection(
    _In_ ULONG PinId, _In_ PKSDATARANGE DataRange, _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG OutputBufferLength,
    _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat,
    _Out_ PULONG ResultantFormatLength) {
  UNREFERENCED_PARAMETER(PinId);
  UNREFERENCED_PARAMETER(DataRange);
  UNREFERENCED_PARAMETER(MatchingDataRange);
  UNREFERENCED_PARAMETER(OutputBufferLength);
  UNREFERENCED_PARAMETER(ResultantFormat);
  UNREFERENCED_PARAMETER(ResultantFormatLength);
  return STATUS_NOT_IMPLEMENTED;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::Init(_In_ PUNKNOWN UnknownAdapter,
                                                _In_ PRESOURCELIST ResourceList,
                                                _In_ PPORTTOPOLOGY Port) {
  UNREFERENCED_PARAMETER(UnknownAdapter);
  UNREFERENCED_PARAMETER(ResourceList);
  if (!Port) return STATUS_INVALID_PARAMETER;
  m_Port = Port;
  m_Port->AddRef();
  return STATUS_SUCCESS;
}

/* ==================== Topology Property Handlers ==================== */

static NTSTATUS TopoPropertyVolume(_In_ PPCPROPERTY_REQUEST PropertyRequest) {
  CMiniportTopology *topo = (CMiniportTopology *)PropertyRequest->MajorTarget;
  CMtkAw87391AudioAdapter *adapter = topo ? topo->Adapter() : NULL;
  BOOLEAN isMic = (PropertyRequest->Node == MTK_AUD_TOPO_NODE_MIC_VOLUME) ? TRUE : FALSE;
  if (!adapter) return STATUS_INVALID_DEVICE_STATE;

  if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT) {
    ULONG totalLen = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) +
                     sizeof(KSPROPERTY_STEPPING_LONG);
    if (PropertyRequest->ValueSize == 0) {
      PropertyRequest->ValueSize = totalLen;
      return STATUS_BUFFER_OVERFLOW;
    }
    if (PropertyRequest->ValueSize < sizeof(KSPROPERTY_DESCRIPTION)) {
      return STATUS_BUFFER_TOO_SMALL;
    }
    PKSPROPERTY_DESCRIPTION desc = (PKSPROPERTY_DESCRIPTION)PropertyRequest->Value;
    RtlZeroMemory(desc, PropertyRequest->ValueSize);
    desc->AccessFlags = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
    desc->DescriptionSize = totalLen;
    desc->PropTypeSet.Set = KSPROPTYPESETID_General;
    desc->PropTypeSet.Id = VT_I4;
    desc->MembersListCount = 1;
    if (PropertyRequest->ValueSize >= totalLen) {
      PKSPROPERTY_MEMBERSHEADER hdr = (PKSPROPERTY_MEMBERSHEADER)(desc + 1);
      hdr->MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
      hdr->MembersSize = sizeof(KSPROPERTY_STEPPING_LONG);
      hdr->MembersCount = 1;
      hdr->Flags = KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL |
                   KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_UNIFORM;
      PKSPROPERTY_STEPPING_LONG step = (PKSPROPERTY_STEPPING_LONG)(hdr + 1);
      step->SteppingDelta = 32768; /* 0.5 dB */
      step->Bounds.SignedMinimum = isMic ? -(24 * 65536) : -(64 * 65536);
      step->Bounds.SignedMaximum = isMic ? (24 * 65536) : 0;
      PropertyRequest->ValueSize = totalLen;
    } else {
      PropertyRequest->ValueSize = sizeof(KSPROPERTY_DESCRIPTION);
    }
    return STATUS_SUCCESS;
  }

  if (PropertyRequest->ValueSize < sizeof(LONG) || !PropertyRequest->Value) {
    return STATUS_BUFFER_TOO_SMALL;
  }
  LONG *val = (LONG *)PropertyRequest->Value;
  if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET) {
    *val = (LONG)(isMic ? adapter->GetMicVolumeDb() : adapter->GetVolumeDb());
    PropertyRequest->ValueSize = sizeof(LONG);
    return STATUS_SUCCESS;
  }
  if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET) {
    if (isMic) adapter->SetMicVolumeDb((int32_t)(*val));
    else adapter->SetVolumeDb((int32_t)(*val));
    return STATUS_SUCCESS;
  }
  return STATUS_INVALID_PARAMETER;
}

static NTSTATUS TopoPropertyMute(_In_ PPCPROPERTY_REQUEST PropertyRequest) {
  CMiniportTopology *topo = (CMiniportTopology *)PropertyRequest->MajorTarget;
  CMtkAw87391AudioAdapter *adapter = topo ? topo->Adapter() : NULL;
  BOOLEAN isMic = (PropertyRequest->Node == MTK_AUD_TOPO_NODE_MIC_MUTE) ? TRUE : FALSE;
  if (!adapter) return STATUS_INVALID_DEVICE_STATE;

  if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT) {
    if (PropertyRequest->ValueSize < sizeof(ULONG)) {
      PropertyRequest->ValueSize = sizeof(ULONG);
      return STATUS_BUFFER_OVERFLOW;
    }
    *(PULONG)PropertyRequest->Value = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
    PropertyRequest->ValueSize = sizeof(ULONG);
    return STATUS_SUCCESS;
  }

  if (PropertyRequest->ValueSize < sizeof(BOOL) || !PropertyRequest->Value) {
    return STATUS_BUFFER_TOO_SMALL;
  }
  BOOL *val = (BOOL *)PropertyRequest->Value;
  if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET) {
    *val = (isMic ? adapter->GetMicMute() : adapter->GetMute()) ? TRUE : FALSE;
    PropertyRequest->ValueSize = sizeof(BOOL);
    return STATUS_SUCCESS;
  }
  if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET) {
    if (isMic) adapter->SetMicMute((*val) ? TRUE : FALSE);
    else adapter->SetMute((*val) ? TRUE : FALSE);
    return STATUS_SUCCESS;
  }
  return STATUS_INVALID_PARAMETER;
}

static NTSTATUS TopoPropertyJackDesc(_In_ PPCPROPERTY_REQUEST PropertyRequest) {
  ULONG pinId = 0;
  if (PropertyRequest->InstanceSize >= sizeof(ULONG) && PropertyRequest->Instance) {
    pinId = *(PULONG)PropertyRequest->Instance;
  }
  if (pinId != MTK_AUD_TOPO_PIN_SPEAKER_OUT && pinId != MTK_AUD_TOPO_PIN_MIC_IN) {
    return STATUS_INVALID_PARAMETER;
  }

  if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT) {
    if (PropertyRequest->ValueSize < sizeof(ULONG)) {
      PropertyRequest->ValueSize = sizeof(ULONG);
      return STATUS_BUFFER_OVERFLOW;
    }
    *(PULONG)PropertyRequest->Value = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT;
    PropertyRequest->ValueSize = sizeof(ULONG);
    return STATUS_SUCCESS;
  }

  if (PropertyRequest->PropertyItem->Id == KSPROPERTY_JACK_DESCRIPTION) {
    ULONG need = sizeof(KSMULTIPLE_ITEM) + sizeof(KSJACK_DESCRIPTION);
    if (PropertyRequest->ValueSize == 0) {
      PropertyRequest->ValueSize = need;
      return STATUS_BUFFER_OVERFLOW;
    }
    if (PropertyRequest->ValueSize < need || !PropertyRequest->Value) {
      return STATUS_BUFFER_TOO_SMALL;
    }
    PKSMULTIPLE_ITEM item = (PKSMULTIPLE_ITEM)PropertyRequest->Value;
    item->Size = need;
    item->Count = 1;
    PKSJACK_DESCRIPTION jd = (PKSJACK_DESCRIPTION)(item + 1);
    RtlZeroMemory(jd, sizeof(*jd));
    jd->ChannelMapping = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    jd->Color = 0;
    jd->ConnectionType = eConnTypeAtapiInternal;
    jd->GeoLocation = (pinId == MTK_AUD_TOPO_PIN_MIC_IN) ? eGeoLocTop : eGeoLocBottom;
    jd->GenLocation = eGenLocPrimaryBox;
    jd->PortConnection = ePortConnIntegratedDevice;
    jd->IsConnected = TRUE;
    PropertyRequest->ValueSize = need;
    return STATUS_SUCCESS;
  }

  if (PropertyRequest->PropertyItem->Id == KSPROPERTY_JACK_DESCRIPTION2) {
    ULONG need = sizeof(KSMULTIPLE_ITEM) + sizeof(KSJACK_DESCRIPTION2);
    if (PropertyRequest->ValueSize == 0) {
      PropertyRequest->ValueSize = need;
      return STATUS_BUFFER_OVERFLOW;
    }
    if (PropertyRequest->ValueSize < need || !PropertyRequest->Value) {
      return STATUS_BUFFER_TOO_SMALL;
    }
    PKSMULTIPLE_ITEM item = (PKSMULTIPLE_ITEM)PropertyRequest->Value;
    item->Size = need;
    item->Count = 1;
    PKSJACK_DESCRIPTION2 jd2 = (PKSJACK_DESCRIPTION2)(item + 1);
    RtlZeroMemory(jd2, sizeof(*jd2));
    jd2->DeviceStateInfo = 0;
    jd2->JackCapabilities = JACKDESC2_PRESENCE_DETECT_CAPABILITY;
    PropertyRequest->ValueSize = need;
    return STATUS_SUCCESS;
  }

  return STATUS_INVALID_PARAMETER;
}

NTSTATUS CreateMiniportTopology(_Out_ PUNKNOWN *Unknown, _In_opt_ PUNKNOWN UnknownOuter,
                                _In_ POOL_TYPE PoolType, _In_ CMtkAw87391AudioAdapter *Adapter) {
  if (!Unknown || !Adapter) return STATUS_INVALID_PARAMETER;
  CMiniportTopology *m = new (PoolType, MTK_AUDIO_POOL_TAG) CMiniportTopology(UnknownOuter, Adapter);
  if (!m) return STATUS_INSUFFICIENT_RESOURCES;
  *Unknown = PUNKNOWN(PMINIPORTTOPOLOGY(m));
  (*Unknown)->AddRef();
  return STATUS_SUCCESS;
}
