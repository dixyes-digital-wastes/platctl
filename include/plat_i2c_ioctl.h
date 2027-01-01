// SPDX-License-Identifier: MIT
#pragma once

// Universal cross-platform kernel/user IOCTL ABI for platform I2C controllers
// (e.g., DesignWare I2C, Hi1620, Phytium D3000 I2C, etc.)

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
// {7e4a0001-012c-4b82-9a10-d1c0012c0001}
DEFINE_GUID(
    GUID_DEVINTERFACE_PLAT_I2C,
    0x7e4a0001, 0x012c, 0x4b82,
    0x9a, 0x10, 0xd1, 0xc0, 0x01, 0x2c, 0x00, 0x01
);
#endif

#define PLAT_I2C_ABI_VERSION            1u
#define FILE_DEVICE_PLAT_I2C            0x8033u
#define PLAT_I2C_ID_STR_MAX             32u
#define PLAT_I2C_MAX_XFER_BYTES         64u

// Flags for PLAT_I2C_INFO.Flags
#define PLAT_I2C_FLAG_READY             (1u << 0)
#define PLAT_I2C_FLAG_HAS_10BIT         (1u << 1)
#define PLAT_I2C_FLAG_HAS_FAST_MODE     (1u << 2)
#define PLAT_I2C_FLAG_HAS_DSD_TIMING    (1u << 3)

// Probe modes for PLAT_I2C_SCAN_REQ.ProbeMode
#define PLAT_I2C_PROBE_READ_1B          0u  // Safe non-destructive 1-byte read probe (default)
#define PLAT_I2C_PROBE_WRITE_0B         1u  // Reserved / optional quick-write where supported

// Per-address status values in PLAT_I2C_SCAN_RESULT.StatusPerAddr[128]
#define PLAT_I2C_ADDR_NONE              0u  // NACK / absent
#define PLAT_I2C_ADDR_PRESENT           1u  // ACKed
#define PLAT_I2C_ADDR_BUS_ERROR         2u  // Timeout / arbitration lost / bus stuck
#define PLAT_I2C_ADDR_SKIPPED           3u  // Outside requested range or reserved

// Flags for PLAT_I2C_XFER.Flags
#define PLAT_I2C_XFER_FLAG_10BIT        (1u << 0)

#ifdef _WIN32
#define IOCTL_PLAT_I2C_GET_INFO \
    CTL_CODE(FILE_DEVICE_PLAT_I2C, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_I2C_SCAN \
    CTL_CODE(FILE_DEVICE_PLAT_I2C, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

#define IOCTL_PLAT_I2C_XFER \
    CTL_CODE(FILE_DEVICE_PLAT_I2C, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#endif

typedef struct _PLAT_I2C_INFO {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT8  DriverName[PLAT_I2C_ID_STR_MAX];
    UINT8  ChipName[PLAT_I2C_ID_STR_MAX];
    UINT32 ControllerUid;
    UINT32 InputClockHz;
    UINT32 DefaultBusSpeedHz;
    UINT32 Flags;
    UINT32 TxFifoDepth;
    UINT32 RxFifoDepth;
    UINT32 HardwareVersion;
    UINT32 Reserved;
} PLAT_I2C_INFO;

typedef struct _PLAT_I2C_SCAN_REQ {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT16 StartAddr;
    UINT16 EndAddr;
    UINT32 SpeedHz;
    UINT32 ProbeMode;
    UINT32 Flags;
} PLAT_I2C_SCAN_REQ;

typedef struct _PLAT_I2C_SCAN_RESULT {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT16 StartAddr;
    UINT16 EndAddr;
    UINT32 SpeedHz;
    UINT32 ProbeMode;
    UINT32 FoundCount;
    UINT32 ErrorCount;
    UINT8  PresentBitmap[16];
    UINT8  SampleByte[128];
    UINT8  StatusPerAddr[128];
} PLAT_I2C_SCAN_RESULT;

typedef struct _PLAT_I2C_XFER {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT16 Address;
    UINT16 TxBytes;
    UINT16 RxBytes;
    UINT16 Flags;
    UINT32 SpeedHz;
    INT32  TransferStatus;
    UINT8  TxData[PLAT_I2C_MAX_XFER_BYTES];
    UINT8  RxData[PLAT_I2C_MAX_XFER_BYTES];
} PLAT_I2C_XFER;
