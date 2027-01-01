// SPDX-License-Identifier: MIT
#pragma once

// Universal cross-platform kernel/user IOCTL ABI for platform SPI controllers
// (e.g., DesignWare SPI, Hi1620, Phytium D3000 SPI, etc.)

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
// {7e4a0001-0501-4b82-9a10-d1c005010001}
DEFINE_GUID(
    GUID_DEVINTERFACE_PLAT_SPI,
    0x7e4a0001, 0x0501, 0x4b82,
    0x9a, 0x10, 0xd1, 0xc0, 0x05, 0x01, 0x00, 0x01
);
#endif

#define PLAT_SPI_ABI_VERSION            1u
#define FILE_DEVICE_PLAT_SPI            0x8034u
#define PLAT_SPI_ID_STR_MAX             32u
#define PLAT_SPI_MAX_SCAN_CS            8u
#define PLAT_SPI_MAX_XFER_BYTES         256u
#define PLAT_SPI_MAX_CUSTOM_PROBE       16u
#define PLAT_SPI_JEDEC_LEN              6u

// Flags for PLAT_SPI_INFO.Flags
#define PLAT_SPI_FLAG_READY             (1u << 0)
#define PLAT_SPI_FLAG_HAS_GPIO_CS       (1u << 1)
#define PLAT_SPI_FLAG_HAS_NATIVE_CS     (1u << 2)
#define PLAT_SPI_FLAG_FULL_DUPLEX       (1u << 3)

// Entry flags for PLAT_SPI_SCAN_ENTRY.Flags
#define PLAT_SPI_CS_FLAG_VALID          (1u << 0)
#define PLAT_SPI_CS_FLAG_GPIO_CS        (1u << 1)
#define PLAT_SPI_CS_FLAG_MISO_ACTIVE    (1u << 2)  // MISO returned non-trivial data (neither all-0x00 nor all-0xFF)
#define PLAT_SPI_CS_FLAG_JEDEC_VALID    (1u << 3)  // 0x9F probe returned non-0x00/non-0xFF JEDEC ID
#define PLAT_SPI_CS_FLAG_MISO_ALL_FF    (1u << 4)
#define PLAT_SPI_CS_FLAG_MISO_ALL_00    (1u << 5)

#ifdef _WIN32
#define IOCTL_PLAT_SPI_GET_INFO \
    CTL_CODE(FILE_DEVICE_PLAT_SPI, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_SPI_SCAN \
    CTL_CODE(FILE_DEVICE_PLAT_SPI, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

#define IOCTL_PLAT_SPI_XFER \
    CTL_CODE(FILE_DEVICE_PLAT_SPI, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#endif

typedef struct _PLAT_SPI_INFO {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT8  DriverName[PLAT_SPI_ID_STR_MAX];
    UINT8  ChipName[PLAT_SPI_ID_STR_MAX];
    UINT32 ControllerUid;
    UINT32 InputClockHz;
    UINT32 MinSpeedHz;
    UINT32 MaxSpeedHz;
    UINT32 FifoDepth;
    UINT32 NumCs;
    UINT32 GpioCsCount;
    UINT32 HardwareVersion;
    UINT32 Flags;
} PLAT_SPI_INFO;

typedef struct _PLAT_SPI_SCAN_REQ {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT32 StartCs;
    UINT32 EndCs;
    UINT32 SpeedHz;
    UINT8  SpiMode;
    UINT8  CustomTxLen;
    UINT16 Flags;
    UINT8  CustomTx[PLAT_SPI_MAX_CUSTOM_PROBE];
} PLAT_SPI_SCAN_REQ;

typedef struct _PLAT_SPI_SCAN_ENTRY {
    UINT32 ChipSelect;
    UINT32 SpeedHz;
    UINT8  SpiMode;
    UINT8  CustomRxLen;
    UINT16 Reserved;
    UINT32 Flags;
    INT32  ProbeStatus;
    // Response bytes after the 0x9F JEDEC RDID opcode (full-duplex rx[1..6]
    // for TX {0x9F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}).
    UINT8  JedecId[PLAT_SPI_JEDEC_LEN];
    // Raw full-duplex RX bytes for Status Register probe TX {0x05, 0x00, 0x00, 0x00};
    // StatusRx[0] is received during the 0x05 opcode and StatusRx[1] is SR1.
    UINT8  StatusRx[4];
    UINT8  CustomRx[PLAT_SPI_MAX_CUSTOM_PROBE];
    UINT8  Pad[2];
} PLAT_SPI_SCAN_ENTRY;

typedef struct _PLAT_SPI_SCAN_RESULT {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT32 EntryCount;
    UINT32 ActiveCount;
    PLAT_SPI_SCAN_ENTRY Entries[PLAT_SPI_MAX_SCAN_CS];
} PLAT_SPI_SCAN_RESULT;

typedef struct _PLAT_SPI_XFER {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT32 ChipSelect;
    UINT32 SpeedHz;
    UINT8  SpiMode;
    UINT8  BitsPerWord;
    UINT16 Length;
    UINT32 Flags;
    INT32  TransferStatus;
    UINT8  TxData[PLAT_SPI_MAX_XFER_BYTES];
    UINT8  RxData[PLAT_SPI_MAX_XFER_BYTES];
} PLAT_SPI_XFER;
