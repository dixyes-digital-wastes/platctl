// SPDX-License-Identifier: MIT
#pragma once

// Universal cross-platform kernel/user IOCTL ABI for platform SPI NOR Flash controllers
// (e.g., Hi1620 HISI0343 SFC v3xx, Phytium D3000 QSPI, etc.)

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
// {7e4a0001-5fc0-4b82-9a10-d1c05fc00001}
DEFINE_GUID(
    GUID_DEVINTERFACE_PLAT_SFC,
    0x7e4a0001, 0x5fc0, 0x4b82,
    0x9a, 0x10, 0xd1, 0xc0, 0x5f, 0xc0, 0x00, 0x01
);
#endif

#define PLAT_SFC_ABI_VERSION            1u
#define FILE_DEVICE_PLAT_SFC            0x8032u
#define PLAT_SFC_ID_STR_MAX             32u

#define PLAT_SFC_MAX_READ_CHUNK         65536u
#define PLAT_SFC_JEDEC_MAX_LEN          6u
#define PLAT_SFC_SFDP_MAX_DWORDS        16u

#define PLAT_SFC_FLAG_READ_ONLY         (1u << 0)
#define PLAT_SFC_FLAG_JEDEC_VALID       (1u << 1)
#define PLAT_SFC_FLAG_SFDP_VALID        (1u << 2)
#define PLAT_SFC_FLAG_ADDR_4BYTE        (1u << 3)

#ifdef _WIN32
#define IOCTL_PLAT_SFC_GET_INFO \
    CTL_CODE(FILE_DEVICE_PLAT_SFC, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_SFC_READ \
    CTL_CODE(FILE_DEVICE_PLAT_SFC, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)
#endif

typedef struct _PLAT_SFC_INFO {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT8  DriverName[PLAT_SFC_ID_STR_MAX];
    UINT8  ChipName[PLAT_SFC_ID_STR_MAX];
    UINT32 ControllerVersion;
    UINT32 HostCaps;
    UINT32 Flags;
    UINT32 ActiveCs;
    UINT32 NumCs;
    UINT32 FlashSizeBytes;
    UINT32 PageSizeBytes;
    UINT32 SectorSizeBytes;
    UINT8  JedecId[PLAT_SFC_JEDEC_MAX_LEN];
    UINT8  JedecLen;
    UINT8  ReadOpcode;
    UINT8  ReadDummyCycles; // Dummy clock cycles (e.g., dummyBytes * 8 in 1-1-1 SPI mode; 0 for 0x03/0x13)
    UINT8  AddrWidthBytes;
    UINT16 Reserved;
    UINT32 SfdpBfpDwords;
    UINT32 SfdpBfp[PLAT_SFC_SFDP_MAX_DWORDS];
} PLAT_SFC_INFO;

typedef struct _PLAT_SFC_READ_REQ {
    UINT32 Offset;
    UINT32 Length;
    UINT32 ChipSelect;
    UINT32 Flags;
} PLAT_SFC_READ_REQ;
