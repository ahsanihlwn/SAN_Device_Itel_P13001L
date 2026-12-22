/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MID_POGO_POGO_INTERFACE_H
#define MID_POGO_POGO_INTERFACE_H
#define MID_POGO_IOCTL_STATUS CTL_CODE(FILE_DEVICE_UNKNOWN,0x801,METHOD_BUFFERED,FILE_READ_ACCESS)
#define MID_POGO_IOCTL_VM_REPORT CTL_CODE(FILE_DEVICE_UNKNOWN,0x802,METHOD_BUFFERED,FILE_WRITE_ACCESS)
#define MID_POGO_IOCTL_VM_WIRE CTL_CODE(FILE_DEVICE_UNKNOWN,0x803,METHOD_BUFFERED,FILE_WRITE_ACCESS)
#define MID_POGO_IOCTL_RAWLOG CTL_CODE(FILE_DEVICE_UNKNOWN,0x804,METHOD_BUFFERED,FILE_READ_ACCESS)
#define MID_POGO_RAWLOG_ENTRIES 512
typedef struct {
  unsigned long Size,Version,HardwareMode,RxBytes,Reports,Errors,Submitted,Lsr,Fault;
} MID_POGO_STATUS;
typedef char MID_POGO_STATUS_ABI_must_be_36_bytes[(sizeof(MID_POGO_STATUS)==36)?1:-1];
/* Ring of the last raw UART2 bytes with millisecond timestamps (oldest at Head). */
typedef struct {
  unsigned long Size,Total,Head;
  unsigned long WheelMult,PanMult,FeatureGets,FeatureSets,FeatureBad,BadInfo,
    Touching,Mode,Held,Touches,Lifts,Flicks,Holds;
  long VirtX,VirtY,VelX,VelY;
  unsigned long Time[MID_POGO_RAWLOG_ENTRIES];
  unsigned char Byte[MID_POGO_RAWLOG_ENTRIES];
} MID_POGO_RAWLOG;
#define MID_POGO_IOCTL_FRAMELOG CTL_CODE(FILE_DEVICE_UNKNOWN,0x805,METHOD_BUFFERED,FILE_READ_ACCESS)
#define MID_POGO_FRAMELOG_ENTRIES 1024
/* Ring of the last complete UART frames: Data[0] is the length byte, Data[1] the report ID. */
typedef struct {
  unsigned long Size,Total,Head;
  unsigned long Time[MID_POGO_FRAMELOG_ENTRIES];
  unsigned char Data[MID_POGO_FRAMELOG_ENTRIES][10];
} MID_POGO_FRAMELOG;
#endif
