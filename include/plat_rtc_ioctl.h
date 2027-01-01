// SPDX-License-Identifier: MIT
#pragma once

// Universal cross-platform kernel/user IOCTL ABI for platform hardware RTC drivers
// (e.g., Epson RX8900, Phytium D3000 RTC, etc.)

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
// {7e4a0001-027c-4b82-9a10-d1c0027c0001}
DEFINE_GUID(
    GUID_DEVINTERFACE_PLAT_RTC,
    0x7e4a0001, 0x027c, 0x4b82,
    0x9a, 0x10, 0xd1, 0xc0, 0x02, 0x7c, 0x00, 0x01
);
#endif

#define PLAT_RTC_ABI_VERSION            1u
#define FILE_DEVICE_PLAT_RTC            0x8031u
#define PLAT_RTC_ID_STR_MAX             32u

#define PLAT_RTC_FLAG_VALID             (1u << 0)
#define PLAT_RTC_FLAG_POWER_LOST        (1u << 1)
#define PLAT_RTC_FLAG_TEMP_VALID        (1u << 2)
#define PLAT_RTC_FLAG_UTC_MODE          (1u << 3)
#define PLAT_RTC_FLAG_BOOT_SYNCED       (1u << 4)
#define PLAT_RTC_FLAG_HAL_ACPI_TIME     (1u << 5)

#ifdef _WIN32
#define IOCTL_PLAT_RTC_GET_STATUS \
    CTL_CODE(FILE_DEVICE_PLAT_RTC, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_RTC_GET_TIME \
    CTL_CODE(FILE_DEVICE_PLAT_RTC, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_PLAT_RTC_SET_TIME \
    CTL_CODE(FILE_DEVICE_PLAT_RTC, 0x802, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#endif

typedef struct _PLAT_RTC_STATUS {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT8  DriverName[PLAT_RTC_ID_STR_MAX];
    UINT8  ChipName[PLAT_RTC_ID_STR_MAX];
    UINT32 Flags;
    UINT32 BusAddress;
    UINT8  RawDiag[4];      // Optional driver/chip-specific diagnostic bytes (0 if unused)
    INT32  TempMilliC;
    UINT32 BootSyncCount;
    UINT32 HalReadCount;
    UINT32 HalWriteCount;
    INT32  LastSyncNtStatus;
} PLAT_RTC_STATUS;

typedef struct _PLAT_RTC_TIME {
    UINT32 AbiVersion;
    UINT32 Size;
    UINT16 Year;            // 2000..2099
    UINT8  Month;           // 1..12
    UINT8  Day;             // 1..31
    UINT8  Weekday;         // 0..6 (Sunday=0 .. Saturday=6)
    UINT8  Hour;            // 0..23
    UINT8  Minute;          // 0..59
    UINT8  Second;          // 0..59
    UINT32 Flags;
    INT32  TempMilliC;
    INT64  SystemTime100ns; // UTC Windows FILETIME/LARGE_INTEGER 100ns ticks since 1601-01-01
} PLAT_RTC_TIME;
