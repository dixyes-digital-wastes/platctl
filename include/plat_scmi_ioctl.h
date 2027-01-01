// SPDX-License-Identifier: MIT
#pragma once

// Universal cross-platform kernel/user IOCTL ABI for platform SCMI controllers
// (e.g., Hi1620 HISI0351, Phytium D3000 SCMI, etc.)

#ifdef _WIN32
#include <guiddef.h>
#else
#include <stdint.h>
#ifndef PLAT_IOCTL_TYPES_DEFINED
#define PLAT_IOCTL_TYPES_DEFINED
typedef int8_t   INT8;
typedef uint8_t  UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef int32_t  INT32;
typedef int64_t  INT64;
#endif
#endif

#ifdef _WIN32
// {7e4a0001-5c01-4b82-9a10-d1c05c010001}
DEFINE_GUID(
    GUID_DEVINTERFACE_PLAT_SCMI,
    0x7e4a0001, 0x5c01, 0x4b82,
    0x9a, 0x10, 0xd1, 0xc0, 0x5c, 0x01, 0x00, 0x01
);
#endif

#define PLAT_SCMI_ABI_VERSION           1u
#define FILE_DEVICE_PLAT_SCMI           0x8030u

#define PLAT_SCMI_MAX_PROTOCOLS         32u
#define PLAT_SCMI_MAX_RAW_PAYLOAD       96u
#define PLAT_SCMI_NAME_MAX              16u
#define PLAT_SCMI_ID_STR_MAX            32u

#define PLAT_SCMI_FLAG_SHMEM_MAPPED     (1u << 0)
#define PLAT_SCMI_FLAG_FW_ONLINE        (1u << 1)
#define PLAT_SCMI_FLAG_POLLING_MODE     (1u << 2)
#define PLAT_SCMI_FLAG_HAS_THERMAL      (1u << 3)

#ifdef _WIN32
#define IOCTL_PLAT_SCMI_GET_INFO \
    CTL_CODE(FILE_DEVICE_PLAT_SCMI, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_SCMI_GET_SENSOR_DESC \
    CTL_CODE(FILE_DEVICE_PLAT_SCMI, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_SCMI_READ_SENSOR \
    CTL_CODE(FILE_DEVICE_PLAT_SCMI, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_SCMI_RAW_XFER \
    CTL_CODE(FILE_DEVICE_PLAT_SCMI, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#endif

typedef struct _PLAT_SCMI_INFO {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT8  DriverName[PLAT_SCMI_ID_STR_MAX];
    UINT8  ChipName[PLAT_SCMI_ID_STR_MAX];
    UINT64 DoorbellPhysBase;
    UINT64 ShmemPhysBase;
    UINT32 ShmemSize;
    UINT32 Flags;
    UINT32 ProtocolVersion;
    UINT32 ImplVersion;
    UINT32 NumAgents;
    UINT32 NumProtocols;
    UINT8  VendorId[PLAT_SCMI_NAME_MAX];
    UINT8  SubVendorId[PLAT_SCMI_NAME_MAX];
    UINT8  Protocols[PLAT_SCMI_MAX_PROTOCOLS];
    UINT32 SensorCount;
    UINT32 ClockCount;
    UINT32 PerfDomainCount;
    UINT32 PowerDomainCount;
} PLAT_SCMI_INFO;

typedef struct _PLAT_SCMI_SENSOR_REQ {
    UINT32 SensorId;
} PLAT_SCMI_SENSOR_REQ;

typedef struct _PLAT_SCMI_SENSOR_DESC {
    UINT32 SensorId;
    UINT32 AttrsLow;
    UINT32 AttrsHigh;
    UINT8  SensorType;
    INT8   Exponent;
    UINT16 Reserved;
    UINT32 UpdateIntervalRaw;
    UINT8  Name[PLAT_SCMI_NAME_MAX];
} PLAT_SCMI_SENSOR_DESC;

typedef struct _PLAT_SCMI_SENSOR_READING {
    UINT32 SensorId;
    INT32  ScmiStatus;
    UINT32 RawLow;
    UINT32 RawHigh;
    INT64  RawValue;
    INT64  ScaledMilliValue;
    UINT32 HasTimestamp;
    UINT32 Reserved;
    UINT64 Timestamp;
} PLAT_SCMI_SENSOR_READING;

typedef struct _PLAT_SCMI_RAW_XFER {
    UINT8  ProtocolId;
    UINT8  MessageId;
    UINT16 TxBytes;
    UINT16 RxBytes;
    UINT16 Flags;
    INT32  ScmiStatus;
    UINT8  Payload[PLAT_SCMI_MAX_RAW_PAYLOAD];
} PLAT_SCMI_RAW_XFER;
