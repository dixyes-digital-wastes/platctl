// SPDX-License-Identifier: MIT
//
// platctl — Universal Cross-Platform Windows CLI Utility
//
// Discovers and controls platform drivers implementing the MIT IOCTL ABIs:
//   - GUID_DEVINTERFACE_PLAT_RTC  (plat_rtc_ioctl.h)
//   - GUID_DEVINTERFACE_PLAT_SFC  (plat_sfc_ioctl.h)
//   - GUID_DEVINTERFACE_PLAT_SCMI (plat_scmi_ioctl.h)
//   - GUID_DEVINTERFACE_PLAT_I2C  (plat_i2c_ioctl.h)
//   - GUID_DEVINTERFACE_PLAT_SPI  (plat_spi_ioctl.h)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <initguid.h>

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "plat_rtc_ioctl.h"
#include "plat_sfc_ioctl.h"
#include "plat_scmi_ioctl.h"
#include "plat_i2c_ioctl.h"
#include "plat_spi_ioctl.h"
#include "platctl_parse.h"
#include "platctl_spd.h"
#include "platctl_sfp.h"
#include "platctl_ec.h"

#define PLATCTL_MAX_DEVICES     32
#define PLATCTL_PATH_CHARS      512
#define PLATCTL_MAX_HEX_DUMP    4096u

static int EnumerateInterfacePathsW(
    const GUID *interfaceGuid,
    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS],
    int maxCount
) {
    HDEVINFO devInfo = SetupDiGetClassDevsW(
        interfaceGuid,
        NULL,
        NULL,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE
    );
    if (devInfo == INVALID_HANDLE_VALUE) {
        return 0;
    }

    int count = 0;
    for (DWORD idx = 0u; count < maxCount; idx++) {
        SP_DEVICE_INTERFACE_DATA ifData;
        memset(&ifData, 0, sizeof(ifData));
        ifData.cbSize = (DWORD)sizeof(ifData);
        if (!SetupDiEnumDeviceInterfaces(devInfo, NULL, interfaceGuid, idx, &ifData)) {
            break;
        }

        DWORD reqSize = 0u;
        BOOL probeOk = SetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, NULL, 0u, &reqSize, NULL);
        if (probeOk ||
            GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
            reqSize < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) ||
            reqSize > 4096u) {
            continue;
        }

        BYTE *detailBuf = (BYTE *)calloc(1u, reqSize);
        if (detailBuf == NULL) {
            break;
        }

        PSP_DEVICE_INTERFACE_DETAIL_DATA_W detail =
            (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)detailBuf;
        detail->cbSize = (DWORD)sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

        if (SetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, detail, reqSize, NULL, NULL)) {
            if (wcslen(detail->DevicePath) < PLATCTL_PATH_CHARS) {
                wcscpy_s(paths[count], PLATCTL_PATH_CHARS, detail->DevicePath);
                count++;
            }
        }
        free(detailBuf);
    }

    SetupDiDestroyDeviceInfoList(devInfo);
    return count;
}

static void PrintIoctlError(const char *ioctlName, DWORD err) {
    if (err == ERROR_ACCESS_DENIED) {
        fprintf(stderr,
            "%s failed: Access denied (err=5): administrator privileges are required for this operation.\n",
            ioctlName);
    } else {
        fprintf(stderr, "%s failed (err=%lu)\n", ioctlName, err);
    }
}

static HANDLE TryOpenDevicePathW(const wchar_t *path, DWORD desiredAccess, DWORD *outErr) {
    HANDLE handle = CreateFileW(
        path,
        desiredAccess,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_EXISTING,
        0u,
        NULL
    );
    if (outErr != NULL) {
        *outErr = (handle == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
    }
    return handle;
}

static HANDLE OpenDevicePathW(const wchar_t *path, DWORD desiredAccess) {
    DWORD err = ERROR_SUCCESS;
    HANDLE handle = TryOpenDevicePathW(path, desiredAccess, &err);
    if (handle == INVALID_HANDLE_VALUE) {
        if (err == ERROR_ACCESS_DENIED) {
            fwprintf(stderr,
                L"Failed to open %ls: Access denied (err=5): administrator privileges are required for this operation.\n",
                path);
        } else {
            fwprintf(stderr, L"Failed to open %ls (err=%lu)\n", path, err);
        }
    }
    return handle;
}

static HANDLE OpenIndexedDevice(
    const GUID *interfaceGuid,
    const char *kindName,
    int deviceIndex,
    DWORD desiredAccess
) {
    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int count = EnumerateInterfacePathsW(interfaceGuid, paths, PLATCTL_MAX_DEVICES);
    if (count <= 0) {
        fprintf(stderr, "No %s platform device found (driver not loaded or device missing).\n", kindName);
        return INVALID_HANDLE_VALUE;
    }
    if (deviceIndex < 0 || deviceIndex >= count) {
        fprintf(stderr, "%s device index %d out of range (found %d).\n", kindName, deviceIndex, count);
        return INVALID_HANDLE_VALUE;
    }
    return OpenDevicePathW(paths[deviceIndex], desiredAccess);
}

static void PrintHexDump(uint32_t baseOffset, const uint8_t *buf, uint32_t len) {
    for (uint32_t off = 0u; off < len; off += 16u) {
        printf("%08X: ", baseOffset + off);
        for (uint32_t i = 0u; i < 16u; i++) {
            if (off + i < len) {
                printf("%02X ", buf[off + i]);
            } else {
                printf("   ");
            }
            if (i == 7u) {
                printf(" ");
            }
        }
        printf(" |");
        for (uint32_t i = 0u; i < 16u && (off + i) < len; i++) {
            uint8_t ch = buf[off + i];
            putchar((ch >= 0x20u && ch <= 0x7Eu) ? (int)ch : '.');
        }
        printf("|\n");
    }
}

static const char *ScmiStatusName(INT32 st) {
    switch (st) {
    case 0:   return "SUCCESS";
    case -1:  return "NOT_SUPPORTED";
    case -2:  return "INVALID_PARAMETERS";
    case -3:  return "DENIED";
    case -4:  return "NOT_FOUND";
    case -5:  return "OUT_OF_RANGE";
    case -6:  return "BUSY";
    case -7:  return "COMMS_ERROR";
    case -8:  return "GENERIC_ERROR";
    case -9:  return "HARDWARE_ERROR";
    case -10: return "PROTOCOL_ERROR";
    default:  return "UNKNOWN";
    }
}

static const char *ScmiProtocolName(uint8_t proto) {
    switch (proto) {
    case 0x10u: return "BASE";
    case 0x11u: return "POWER";
    case 0x12u: return "SYSTEM";
    case 0x13u: return "PERF";
    case 0x14u: return "CLOCK";
    case 0x15u: return "SENSOR";
    case 0x16u: return "RESET";
    case 0x17u: return "VOLTAGE";
    default:    return "VENDOR/OTHER";
    }
}

static const char *ScmiSensorTypeName(uint8_t sensorType) {
    switch (sensorType) {
    case 0u:  return "Unspecified";
    case 2u:  return "Temperature (C)";
    case 3u:  return "Temperature (F)";
    case 4u:  return "Temperature (K)";
    case 5u:  return "Voltage (V)";
    case 6u:  return "Current (A)";
    case 7u:  return "Power (W)";
    case 8u:  return "Energy (J)";
    case 12u: return "Frequency (Hz)";
    default:  return "Other";
    }
}

static const char *ScmiSensorUnit(uint8_t sensorType) {
    switch (sensorType) {
    case 2u:  return " C";
    case 3u:  return " F";
    case 4u:  return " K";
    case 5u:  return " V";
    case 6u:  return " A";
    case 7u:  return " W";
    case 8u:  return " J";
    case 12u: return " Hz";
    default:  return "";
    }
}

static void FormatRtcFlags(UINT32 flags, char *buf, size_t bufSize) {
    buf[0] = '\0';
    static const struct { UINT32 bit; const char *name; } kMap[] = {
        { PLAT_RTC_FLAG_VALID,         "VALID" },
        { PLAT_RTC_FLAG_POWER_LOST,    "POWER_LOST" },
        { PLAT_RTC_FLAG_TEMP_VALID,    "TEMP_VALID" },
        { PLAT_RTC_FLAG_UTC_MODE,      "UTC_MODE" },
        { PLAT_RTC_FLAG_BOOT_SYNCED,   "BOOT_SYNCED" },
        { PLAT_RTC_FLAG_HAL_ACPI_TIME, "HAL_ACPI_TIME" }
    };
    bool first = true;
    for (size_t i = 0u; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if ((flags & kMap[i].bit) != 0u) {
            if (!first) {
                strcat_s(buf, bufSize, "|");
            }
            strcat_s(buf, bufSize, kMap[i].name);
            first = false;
        }
    }
    if (first) {
        strcpy_s(buf, bufSize, "NONE");
    }
}

static void FormatSfcFlags(UINT32 flags, char *buf, size_t bufSize) {
    buf[0] = '\0';
    static const struct { UINT32 bit; const char *name; } kMap[] = {
        { PLAT_SFC_FLAG_READ_ONLY,   "READ_ONLY" },
        { PLAT_SFC_FLAG_JEDEC_VALID, "JEDEC_VALID" },
        { PLAT_SFC_FLAG_SFDP_VALID,  "SFDP_VALID" },
        { PLAT_SFC_FLAG_ADDR_4BYTE,  "ADDR_4BYTE" }
    };
    bool first = true;
    for (size_t i = 0u; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if ((flags & kMap[i].bit) != 0u) {
            if (!first) {
                strcat_s(buf, bufSize, "|");
            }
            strcat_s(buf, bufSize, kMap[i].name);
            first = false;
        }
    }
    if (first) {
        strcpy_s(buf, bufSize, "NONE");
    }
}

static void FormatScmiFlags(UINT32 flags, char *buf, size_t bufSize) {
    buf[0] = '\0';
    static const struct { UINT32 bit; const char *name; } kMap[] = {
        { PLAT_SCMI_FLAG_SHMEM_MAPPED, "SHMEM_MAPPED" },
        { PLAT_SCMI_FLAG_FW_ONLINE,    "FW_ONLINE" },
        { PLAT_SCMI_FLAG_POLLING_MODE, "POLLING_MODE" },
        { PLAT_SCMI_FLAG_HAS_THERMAL,  "HAS_THERMAL" }
    };
    bool first = true;
    for (size_t i = 0u; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if ((flags & kMap[i].bit) != 0u) {
            if (!first) {
                strcat_s(buf, bufSize, "|");
            }
            strcat_s(buf, bufSize, kMap[i].name);
            first = false;
        }
    }
    if (first) {
        strcpy_s(buf, bufSize, "NONE");
    }
}

static void FormatI2cFlags(UINT32 flags, char *buf, size_t bufSize) {
    buf[0] = '\0';
    static const struct { UINT32 bit; const char *name; } kMap[] = {
        { PLAT_I2C_FLAG_READY,          "READY" },
        { PLAT_I2C_FLAG_HAS_10BIT,      "10BIT" },
        { PLAT_I2C_FLAG_HAS_FAST_MODE,  "FAST_MODE" },
        { PLAT_I2C_FLAG_HAS_DSD_TIMING, "DSD_TIMING" }
    };
    bool first = true;
    for (size_t i = 0u; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if ((flags & kMap[i].bit) != 0u) {
            if (!first) {
                strcat_s(buf, bufSize, "|");
            }
            strcat_s(buf, bufSize, kMap[i].name);
            first = false;
        }
    }
    if (first) {
        strcpy_s(buf, bufSize, "NONE");
    }
}

static void FormatSpiFlags(UINT32 flags, char *buf, size_t bufSize) {
    buf[0] = '\0';
    static const struct { UINT32 bit; const char *name; } kMap[] = {
        { PLAT_SPI_FLAG_READY,         "READY" },
        { PLAT_SPI_FLAG_HAS_GPIO_CS,   "GPIO_CS" },
        { PLAT_SPI_FLAG_HAS_NATIVE_CS, "NATIVE_CS" },
        { PLAT_SPI_FLAG_FULL_DUPLEX,   "FULL_DUPLEX" }
    };
    bool first = true;
    for (size_t i = 0u; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if ((flags & kMap[i].bit) != 0u) {
            if (!first) {
                strcat_s(buf, bufSize, "|");
            }
            strcat_s(buf, bufSize, kMap[i].name);
            first = false;
        }
    }
    if (first) {
        strcpy_s(buf, bufSize, "NONE");
    }
}

// ============================================================================
// Subcommand: platctl info
// ============================================================================
static int CmdPlatformInfo(void) {
    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int totalFound = 0;

    // 1. RTC devices
    int rtcCount = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_RTC, paths, PLATCTL_MAX_DEVICES);
    printf("RTC Devices (%d):\n", rtcCount);
    totalFound += rtcCount;
    for (int i = 0; i < rtcCount; i++) {
        DWORD openErr = ERROR_SUCCESS;
        HANDLE h = TryOpenDevicePathW(paths[i], GENERIC_READ, &openErr);
        if (h == INVALID_HANDLE_VALUE) {
            if (openErr == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (open failed, err=%lu)\n", i, openErr);
            }
            continue;
        }
        PLAT_RTC_STATUS st;
        memset(&st, 0, sizeof(st));
        DWORD bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_RTC_GET_STATUS, NULL, 0u,
                             &st, (DWORD)sizeof(st), &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (IOCTL_PLAT_RTC_GET_STATUS failed, err=%lu)\n", i, err);
            }
        } else if (bytes < sizeof(st)) {
            printf("  [%d] (IOCTL_PLAT_RTC_GET_STATUS short buffer: got %lu, expected %zu)\n",
                i, bytes, sizeof(st));
        } else if (st.AbiVersion != PLAT_RTC_ABI_VERSION || st.Size != sizeof(st)) {
            printf("  [%d] (IOCTL_PLAT_RTC_GET_STATUS ABI mismatch: ver=%u size=%u, expected ver=%u size=%zu)\n",
                i, st.AbiVersion, st.Size, PLAT_RTC_ABI_VERSION, sizeof(st));
        } else {
            char drv[PLAT_RTC_ID_STR_MAX + 1];
            char chip[PLAT_RTC_ID_STR_MAX + 1];
            char flagsStr[128];
            CopyFixedAscii(drv, sizeof(drv), st.DriverName, sizeof(st.DriverName));
            CopyFixedAscii(chip, sizeof(chip), st.ChipName, sizeof(st.ChipName));
            FormatRtcFlags(st.Flags, flagsStr, sizeof(flagsStr));
            printf("  [%d] %-12s %-20s addr=0x%02X flags=[%s]",
                i, drv, chip, st.BusAddress, flagsStr);
            if ((st.Flags & PLAT_RTC_FLAG_TEMP_VALID) != 0u) {
                printf(" temp=");
                PrintMilliValue(st.TempMilliC);
                printf(" C");
            }
            printf("\n");
        }
        CloseHandle(h);
    }

    // 2. SFC devices
    int sfcCount = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_SFC, paths, PLATCTL_MAX_DEVICES);
    printf("SFC Devices (%d):\n", sfcCount);
    totalFound += sfcCount;
    for (int i = 0; i < sfcCount; i++) {
        DWORD openErr = ERROR_SUCCESS;
        HANDLE h = TryOpenDevicePathW(paths[i], GENERIC_READ, &openErr);
        if (h == INVALID_HANDLE_VALUE) {
            if (openErr == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (open failed, err=%lu)\n", i, openErr);
            }
            continue;
        }
        PLAT_SFC_INFO info;
        memset(&info, 0, sizeof(info));
        DWORD bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_SFC_GET_INFO, NULL, 0u,
                             &info, (DWORD)sizeof(info), &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (IOCTL_PLAT_SFC_GET_INFO failed, err=%lu)\n", i, err);
            }
        } else if (bytes < sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_SFC_GET_INFO short buffer: got %lu, expected %zu)\n",
                i, bytes, sizeof(info));
        } else if (info.AbiVersion != PLAT_SFC_ABI_VERSION || info.Size != sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_SFC_GET_INFO ABI mismatch: ver=%u size=%u, expected ver=%u size=%zu)\n",
                i, info.AbiVersion, info.Size, PLAT_SFC_ABI_VERSION, sizeof(info));
        } else {
            char drv[PLAT_SFC_ID_STR_MAX + 1];
            char chip[PLAT_SFC_ID_STR_MAX + 1];
            char flagsStr[128];
            CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
            CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
            FormatSfcFlags(info.Flags, flagsStr, sizeof(flagsStr));
            printf("  [%d] %-12s %-20s ver=0x%X size=%u B (%u MiB) flags=[%s]\n",
                i, drv, chip, info.ControllerVersion,
                info.FlashSizeBytes, info.FlashSizeBytes / (1024u * 1024u), flagsStr);
        }
        CloseHandle(h);
    }

    // 3. SCMI devices
    int scmiCount = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_SCMI, paths, PLATCTL_MAX_DEVICES);
    printf("SCMI Devices (%d):\n", scmiCount);
    totalFound += scmiCount;
    for (int i = 0; i < scmiCount; i++) {
        DWORD openErr = ERROR_SUCCESS;
        HANDLE h = TryOpenDevicePathW(paths[i], GENERIC_READ, &openErr);
        if (h == INVALID_HANDLE_VALUE) {
            if (openErr == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (open failed, err=%lu)\n", i, openErr);
            }
            continue;
        }
        PLAT_SCMI_INFO info;
        memset(&info, 0, sizeof(info));
        DWORD bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_SCMI_GET_INFO, NULL, 0u,
                             &info, (DWORD)sizeof(info), &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (IOCTL_PLAT_SCMI_GET_INFO failed, err=%lu)\n", i, err);
            }
        } else if (bytes < sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_SCMI_GET_INFO short buffer: got %lu, expected %zu)\n",
                i, bytes, sizeof(info));
        } else if (info.AbiVersion != PLAT_SCMI_ABI_VERSION || info.Size != sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_SCMI_GET_INFO ABI mismatch: ver=%u size=%u, expected ver=%u size=%zu)\n",
                i, info.AbiVersion, info.Size, PLAT_SCMI_ABI_VERSION, sizeof(info));
        } else {
            char drv[PLAT_SCMI_ID_STR_MAX + 1];
            char chip[PLAT_SCMI_ID_STR_MAX + 1];
            char vendor[PLAT_SCMI_NAME_MAX + 1];
            char flagsStr[128];
            CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
            CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
            CopyFixedAscii(vendor, sizeof(vendor), info.VendorId, sizeof(info.VendorId));
            FormatScmiFlags(info.Flags, flagsStr, sizeof(flagsStr));
            printf("  [%d] %-12s %-20s proto=%u.%u vendor=\"%s\" sensors=%u clocks=%u perf=%u power=%u flags=[%s]\n",
                i, drv, chip,
                (info.ProtocolVersion >> 16) & 0xFFFFu,
                info.ProtocolVersion & 0xFFFFu,
                vendor, info.SensorCount, info.ClockCount,
                info.PerfDomainCount, info.PowerDomainCount, flagsStr);
        }
        CloseHandle(h);
    }

    // 4. I2C controllers
    int i2cCount = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_I2C, paths, PLATCTL_MAX_DEVICES);
    printf("I2C Controllers (%d):\n", i2cCount);
    totalFound += i2cCount;
    for (int i = 0; i < i2cCount; i++) {
        DWORD openErr = ERROR_SUCCESS;
        HANDLE h = TryOpenDevicePathW(paths[i], GENERIC_READ, &openErr);
        if (h == INVALID_HANDLE_VALUE) {
            if (openErr == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (open failed, err=%lu)\n", i, openErr);
            }
            continue;
        }
        PLAT_I2C_INFO info;
        memset(&info, 0, sizeof(info));
        DWORD bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_I2C_GET_INFO, NULL, 0u,
                             &info, (DWORD)sizeof(info), &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (IOCTL_PLAT_I2C_GET_INFO failed, err=%lu)\n", i, err);
            }
        } else if (bytes < sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_I2C_GET_INFO short buffer: got %lu, expected %zu)\n",
                i, bytes, sizeof(info));
        } else if (info.AbiVersion != PLAT_I2C_ABI_VERSION || info.Size != sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_I2C_GET_INFO ABI mismatch: ver=%u size=%u, expected ver=%u size=%zu)\n",
                i, info.AbiVersion, info.Size, PLAT_I2C_ABI_VERSION, sizeof(info));
        } else {
            char drv[PLAT_I2C_ID_STR_MAX + 1];
            char chip[PLAT_I2C_ID_STR_MAX + 1];
            char flagsStr[128];
            CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
            CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
            FormatI2cFlags(info.Flags, flagsStr, sizeof(flagsStr));
            printf("  [%d] %-12s %-20s uid=%u clk=%u Hz bus=%u Hz fifo=%u/%u flags=[%s]\n",
                i, drv, chip, info.ControllerUid,
                info.InputClockHz, info.DefaultBusSpeedHz,
                info.TxFifoDepth, info.RxFifoDepth, flagsStr);
        }
        CloseHandle(h);
    }

    // 5. SPI controllers
    int spiCount = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_SPI, paths, PLATCTL_MAX_DEVICES);
    printf("SPI Controllers (%d):\n", spiCount);
    totalFound += spiCount;
    for (int i = 0; i < spiCount; i++) {
        DWORD openErr = ERROR_SUCCESS;
        HANDLE h = TryOpenDevicePathW(paths[i], GENERIC_READ, &openErr);
        if (h == INVALID_HANDLE_VALUE) {
            if (openErr == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (open failed, err=%lu)\n", i, openErr);
            }
            continue;
        }
        PLAT_SPI_INFO info;
        memset(&info, 0, sizeof(info));
        DWORD bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_SPI_GET_INFO, NULL, 0u,
                             &info, (DWORD)sizeof(info), &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                printf("  [%d] (access denied — run as Administrator)\n", i);
            } else {
                printf("  [%d] (IOCTL_PLAT_SPI_GET_INFO failed, err=%lu)\n", i, err);
            }
        } else if (bytes < sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_SPI_GET_INFO short buffer: got %lu, expected %zu)\n",
                i, bytes, sizeof(info));
        } else if (info.AbiVersion != PLAT_SPI_ABI_VERSION || info.Size != sizeof(info)) {
            printf("  [%d] (IOCTL_PLAT_SPI_GET_INFO ABI mismatch: ver=%u size=%u, expected ver=%u size=%zu)\n",
                i, info.AbiVersion, info.Size, PLAT_SPI_ABI_VERSION, sizeof(info));
        } else {
            char drv[PLAT_SPI_ID_STR_MAX + 1];
            char chip[PLAT_SPI_ID_STR_MAX + 1];
            char flagsStr[128];
            CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
            CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
            FormatSpiFlags(info.Flags, flagsStr, sizeof(flagsStr));
            printf("  [%d] %-12s %-20s uid=%u clk=%u Hz max=%u Hz cs=%u(gpio=%u) flags=[%s]\n",
                i, drv, chip, info.ControllerUid,
                info.InputClockHz, info.MaxSpeedHz,
                info.NumCs, info.GpioCsCount, flagsStr);
        }
        CloseHandle(h);
    }

    if (totalFound == 0) {
        printf("No platform devices discovered.\n");
    }
    return 0;
}

// ============================================================================
// Subcommands: platctl rtc {status|get|set}
// ============================================================================
static int CmdRtcStatus(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_RTC, "RTC", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_RTC_STATUS st;
    memset(&st, 0, sizeof(st));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_RTC_GET_STATUS, NULL, 0u,
                              &st, (DWORD)sizeof(st), &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_RTC_GET_STATUS", err);
        return 1;
    }
    if (bytes < sizeof(st)) {
        fprintf(stderr, "IOCTL_PLAT_RTC_GET_STATUS short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(st));
        return 1;
    }
    if (st.AbiVersion != PLAT_RTC_ABI_VERSION || st.Size != sizeof(st)) {
        fprintf(stderr, "IOCTL_PLAT_RTC_GET_STATUS ABI mismatch (ver=%u size=%u)\n",
            st.AbiVersion, st.Size);
        return 1;
    }

    char drv[PLAT_RTC_ID_STR_MAX + 1];
    char chip[PLAT_RTC_ID_STR_MAX + 1];
    char flagsStr[128];
    CopyFixedAscii(drv, sizeof(drv), st.DriverName, sizeof(st.DriverName));
    CopyFixedAscii(chip, sizeof(chip), st.ChipName, sizeof(st.ChipName));
    FormatRtcFlags(st.Flags, flagsStr, sizeof(flagsStr));

    printf("RTC [%d] %s (%s)\n", deviceIndex, drv, chip);
    printf("  BusAddress       : 0x%02X\n", st.BusAddress);
    printf("  Flags            : 0x%08X (%s)\n", st.Flags, flagsStr);
    printf("  RawDiag          : 0x%02X 0x%02X 0x%02X 0x%02X\n",
        st.RawDiag[0], st.RawDiag[1], st.RawDiag[2], st.RawDiag[3]);
    printf("  Temperature      : ");
    if ((st.Flags & PLAT_RTC_FLAG_TEMP_VALID) != 0u) {
        PrintMilliValue(st.TempMilliC);
        printf(" C\n");
    } else {
        printf("N/A\n");
    }
    printf("  BootSyncCount    : %u\n", st.BootSyncCount);
    printf("  HalReadCount     : %u\n", st.HalReadCount);
    printf("  HalWriteCount    : %u\n", st.HalWriteCount);
    printf("  LastSyncNtStatus : 0x%08X\n", (unsigned int)st.LastSyncNtStatus);
    return 0;
}

static int CmdRtcGet(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_RTC, "RTC", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_RTC_TIME tm;
    memset(&tm, 0, sizeof(tm));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_RTC_GET_TIME, NULL, 0u,
                              &tm, (DWORD)sizeof(tm), &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_RTC_GET_TIME", err);
        return 1;
    }
    if (bytes < sizeof(tm)) {
        fprintf(stderr, "IOCTL_PLAT_RTC_GET_TIME short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(tm));
        return 1;
    }
    if (tm.AbiVersion != PLAT_RTC_ABI_VERSION || tm.Size != sizeof(tm)) {
        fprintf(stderr, "IOCTL_PLAT_RTC_GET_TIME ABI mismatch (ver=%u size=%u)\n",
            tm.AbiVersion, tm.Size);
        return 1;
    }

    char flagsStr[128];
    FormatRtcFlags(tm.Flags, flagsStr, sizeof(flagsStr));

    if ((tm.Flags & PLAT_RTC_FLAG_VALID) == 0u) {
        fprintf(stderr,
            "RTC [%d] time is invalid (power lost / uninitialized; flags=0x%08X %s)\n",
            deviceIndex, tm.Flags, flagsStr);
        return 1;
    }

    bool isUtc = ((tm.Flags & PLAT_RTC_FLAG_UTC_MODE) != 0u);

    printf("RTC [%d] Time      : %04u-%02u-%02uT%02u:%02u:%02u%s (%s)\n",
        deviceIndex,
        tm.Year, tm.Month, tm.Day,
        tm.Hour, tm.Minute, tm.Second,
        isUtc ? "Z" : "",
        WeekdayName(tm.Weekday));
    printf("  Mode             : %s\n", isUtc ? "UTC" : "Local");
    printf("  Flags            : 0x%08X (%s)\n", tm.Flags, flagsStr);
    if ((tm.Flags & PLAT_RTC_FLAG_TEMP_VALID) != 0u) {
        printf("  Temperature      : ");
        PrintMilliValue(tm.TempMilliC);
        printf(" C\n");
    }
    printf("  SystemTime100ns  : %lld\n", (long long)tm.SystemTime100ns);
    return 0;
}

static int CmdRtcSet(int deviceIndex, const char *dateStr, const char *timeStr) {
    PLAT_RTC_TIME tm;
    if (!ParseDateTimeArgs(dateStr, timeStr, &tm)) {
        fprintf(stderr, "Invalid date/time. Expected: <YYYY-MM-DD> <HH:MM:SS> (year 2000..2099)\n");
        return 1;
    }

    HANDLE h = OpenIndexedDevice(
        &GUID_DEVINTERFACE_PLAT_RTC, "RTC", deviceIndex, GENERIC_WRITE
    );
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_RTC_SET_TIME, &tm, (DWORD)sizeof(tm),
                              NULL, 0u, &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_RTC_SET_TIME", err);
        return 1;
    }

    printf("RTC [%d] set to %04u-%02u-%02u %02u:%02u:%02u (%s)\n",
        deviceIndex,
        tm.Year, tm.Month, tm.Day,
        tm.Hour, tm.Minute, tm.Second,
        WeekdayName(tm.Weekday));
    return 0;
}

// ============================================================================
// Subcommands: platctl sfc {info|read}
// ============================================================================
static int CmdSfcInfo(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_SFC, "SFC", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_SFC_INFO info;
    memset(&info, 0, sizeof(info));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_SFC_GET_INFO, NULL, 0u,
                              &info, (DWORD)sizeof(info), &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_SFC_GET_INFO", err);
        return 1;
    }
    if (bytes < sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SFC_GET_INFO short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(info));
        return 1;
    }
    if (info.AbiVersion != PLAT_SFC_ABI_VERSION || info.Size != sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SFC_GET_INFO ABI mismatch (ver=%u size=%u)\n",
            info.AbiVersion, info.Size);
        return 1;
    }

    char drv[PLAT_SFC_ID_STR_MAX + 1];
    char chip[PLAT_SFC_ID_STR_MAX + 1];
    char flagsStr[128];
    CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
    CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
    FormatSfcFlags(info.Flags, flagsStr, sizeof(flagsStr));

    printf("SFC [%d] %s (%s)\n", deviceIndex, drv, chip);
    printf("  ControllerVersion : 0x%08X\n", info.ControllerVersion);
    printf("  HostCaps          : 0x%08X\n", info.HostCaps);
    printf("  Flags             : 0x%08X (%s)\n", info.Flags, flagsStr);
    printf("  ChipSelect        : active=%u / numCs=%u\n", info.ActiveCs, info.NumCs);

    uint32_t jedecLen = info.JedecLen;
    if (jedecLen > PLAT_SFC_JEDEC_MAX_LEN) {
        jedecLen = PLAT_SFC_JEDEC_MAX_LEN;
    }
    printf("  JEDEC ID (%u B)    :", jedecLen);
    for (uint32_t i = 0u; i < jedecLen; i++) {
        printf(" %02X", info.JedecId[i]);
    }
    printf("\n");

    printf("  FlashSize         : %u bytes (%u KiB / %u MiB)\n",
        info.FlashSizeBytes,
        info.FlashSizeBytes / 1024u,
        info.FlashSizeBytes / (1024u * 1024u));
    printf("  Geometry          : PageSize=%u B  SectorSize=%u B\n",
        info.PageSizeBytes, info.SectorSizeBytes);
    printf("  ReadConfig        : Opcode=0x%02X  DummyCycles=%u  AddrWidth=%u B\n",
        info.ReadOpcode, info.ReadDummyCycles, info.AddrWidthBytes);

    uint32_t bfpCount = info.SfdpBfpDwords;
    if (bfpCount > PLAT_SFC_SFDP_MAX_DWORDS) {
        bfpCount = PLAT_SFC_SFDP_MAX_DWORDS;
    }
    if (bfpCount > 0u) {
        printf("  SFDP BFP (%u dwords):\n", bfpCount);
        for (uint32_t i = 0u; i < bfpCount; i++) {
            if ((i % 4u) == 0u) {
                printf("    [%02u]", i);
            }
            printf(" %08X", info.SfdpBfp[i]);
            if ((i % 4u) == 3u || (i + 1u) == bfpCount) {
                printf("\n");
            }
        }
    } else {
        printf("  SFDP BFP          : (not present)\n");
    }

    return 0;
}

static int CmdSfcRead(
    int deviceIndex,
    const char *offsetStr,
    const char *lengthStr,
    const char *outFilePath
) {
    uint32_t offset = 0u;
    uint32_t length = 0u;
    if (!ParseU32(offsetStr, 0, &offset) || !ParseU32(lengthStr, 0, &length) || length == 0u) {
        fprintf(stderr, "Invalid offset or length (expected non-zero decimal or 0x hex).\n");
        return 1;
    }
    if (length > (0xFFFFFFFFu - offset)) {
        fprintf(stderr, "Offset + length overflows 32-bit address space.\n");
        return 1;
    }

    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_SFC, "SFC", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    FILE *outFp = NULL;
    if (outFilePath != NULL) {
        errno_t fErr = fopen_s(&outFp, outFilePath, "wb");
        if (fErr != 0 || outFp == NULL) {
            fprintf(stderr, "Failed to open output file '%s' for writing (errno=%d)\n",
                outFilePath, (int)fErr);
            CloseHandle(h);
            return 1;
        }
    }

    uint8_t *chunkBuf = (uint8_t *)malloc(PLAT_SFC_MAX_READ_CHUNK);
    if (chunkBuf == NULL) {
        fprintf(stderr, "Out of memory allocating %u-byte read buffer.\n", PLAT_SFC_MAX_READ_CHUNK);
        if (outFp != NULL) {
            fclose(outFp);
        }
        CloseHandle(h);
        return 1;
    }

    uint32_t curOffset = offset;
    uint32_t remaining = length;
    uint32_t totalRead = 0u;
    uint32_t crc = 0xFFFFFFFFu;
    int rc = 0;

    while (remaining > 0u) {
        uint32_t chunkLen = (remaining > PLAT_SFC_MAX_READ_CHUNK)
            ? PLAT_SFC_MAX_READ_CHUNK
            : remaining;

        PLAT_SFC_READ_REQ req;
        memset(&req, 0, sizeof(req));
        req.Offset = curOffset;
        req.Length = chunkLen;
        req.ChipSelect = 0u;
        req.Flags = 0u;

        DWORD bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_SFC_READ,
                             &req, (DWORD)sizeof(req),
                             chunkBuf, (DWORD)chunkLen,
                             &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                fprintf(stderr,
                    "IOCTL_PLAT_SFC_READ failed at offset 0x%08X len %u: Access denied (err=5): administrator privileges are required for this operation.\n",
                    curOffset, chunkLen);
            } else {
                fprintf(stderr, "IOCTL_PLAT_SFC_READ failed at offset 0x%08X len %u (err=%lu)\n",
                    curOffset, chunkLen, err);
            }
            rc = 1;
            break;
        }
        if (bytes != chunkLen) {
            fprintf(stderr, "Short read at offset 0x%08X: got %lu, expected %u\n",
                curOffset, bytes, chunkLen);
            rc = 1;
            break;
        }

        crc = Crc32Update(crc, chunkBuf, chunkLen);

        if (outFp != NULL) {
            if (fwrite(chunkBuf, 1u, chunkLen, outFp) != chunkLen) {
                fprintf(stderr, "Failed writing to '%s'\n", outFilePath);
                rc = 1;
                break;
            }
        } else if (length <= PLATCTL_MAX_HEX_DUMP) {
            PrintHexDump(curOffset, chunkBuf, chunkLen);
        }

        curOffset += chunkLen;
        totalRead += chunkLen;
        remaining -= chunkLen;
    }

    free(chunkBuf);
    if (outFp != NULL) {
        if (fclose(outFp) != 0) {
            fprintf(stderr, "Failed closing '%s'\n", outFilePath);
            rc = 1;
        }
    }
    CloseHandle(h);

    if (rc == 0) {
        uint32_t finalCrc = crc ^ 0xFFFFFFFFu;
        if (outFilePath != NULL) {
            printf("Read %u bytes from 0x%08X -> '%s' (CRC32=0x%08X)\n",
                totalRead, offset, outFilePath, finalCrc);
        } else if (length > PLATCTL_MAX_HEX_DUMP) {
            printf("Read %u bytes from 0x%08X (CRC32=0x%08X); specify [out.bin] to save (>%u B hex dump omitted).\n",
                totalRead, offset, finalCrc, PLATCTL_MAX_HEX_DUMP);
        } else {
            printf("Read %u bytes from 0x%08X (CRC32=0x%08X)\n",
                totalRead, offset, finalCrc);
        }
    }
    return rc;
}

// ============================================================================
// Subcommands: platctl scmi {info|sensors|read|raw}
// ============================================================================
static int CmdScmiInfo(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_SCMI, "SCMI", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_SCMI_INFO info;
    memset(&info, 0, sizeof(info));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_SCMI_GET_INFO, NULL, 0u,
                              &info, (DWORD)sizeof(info), &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_SCMI_GET_INFO", err);
        return 1;
    }
    if (bytes < sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SCMI_GET_INFO short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(info));
        return 1;
    }
    if (info.AbiVersion != PLAT_SCMI_ABI_VERSION || info.Size != sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SCMI_GET_INFO ABI mismatch (ver=%u size=%u)\n",
            info.AbiVersion, info.Size);
        return 1;
    }

    char drv[PLAT_SCMI_ID_STR_MAX + 1];
    char chip[PLAT_SCMI_ID_STR_MAX + 1];
    char vendor[PLAT_SCMI_NAME_MAX + 1];
    char subVendor[PLAT_SCMI_NAME_MAX + 1];
    char flagsStr[128];
    CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
    CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
    CopyFixedAscii(vendor, sizeof(vendor), info.VendorId, sizeof(info.VendorId));
    CopyFixedAscii(subVendor, sizeof(subVendor), info.SubVendorId, sizeof(info.SubVendorId));
    FormatScmiFlags(info.Flags, flagsStr, sizeof(flagsStr));

    printf("SCMI [%d] %s (%s)\n", deviceIndex, drv, chip);
    printf("  DoorbellPhysBase  : 0x%016llX\n", (unsigned long long)info.DoorbellPhysBase);
    printf("  ShmemPhysBase     : 0x%016llX (size=%u B)\n",
        (unsigned long long)info.ShmemPhysBase, info.ShmemSize);
    printf("  Flags             : 0x%08X (%s)\n", info.Flags, flagsStr);
    printf("  ProtocolVersion   : %u.%u (0x%08X)\n",
        (info.ProtocolVersion >> 16) & 0xFFFFu,
        info.ProtocolVersion & 0xFFFFu,
        info.ProtocolVersion);
    printf("  ImplVersion       : 0x%08X\n", info.ImplVersion);
    printf("  Vendor / SubVendor: \"%s\" / \"%s\" (NumAgents=%u)\n",
        vendor, subVendor, info.NumAgents);

    uint32_t protoCount = info.NumProtocols;
    if (protoCount > PLAT_SCMI_MAX_PROTOCOLS) {
        protoCount = PLAT_SCMI_MAX_PROTOCOLS;
    }
    printf("  Protocols (%u)    :", protoCount);
    for (uint32_t i = 0u; i < protoCount; i++) {
        printf(" 0x%02X(%s)", info.Protocols[i], ScmiProtocolName(info.Protocols[i]));
    }
    printf("\n");

    printf("  Domains           : Sensors=%u  Clocks=%u  Perf=%u  Power=%u\n",
        info.SensorCount, info.ClockCount, info.PerfDomainCount, info.PowerDomainCount);
    return 0;
}

static int CmdScmiSensors(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_SCMI, "SCMI", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_SCMI_INFO info;
    memset(&info, 0, sizeof(info));
    DWORD bytes = 0u;
    if (!DeviceIoControl(h, IOCTL_PLAT_SCMI_GET_INFO, NULL, 0u,
                         &info, (DWORD)sizeof(info), &bytes, NULL)) {
        PrintIoctlError("IOCTL_PLAT_SCMI_GET_INFO", GetLastError());
        CloseHandle(h);
        return 1;
    }
    if (bytes < sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SCMI_GET_INFO short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(info));
        CloseHandle(h);
        return 1;
    }
    if (info.AbiVersion != PLAT_SCMI_ABI_VERSION || info.Size != sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SCMI_GET_INFO ABI mismatch (ver=%u size=%u, expected ver=%u size=%zu)\n",
            info.AbiVersion, info.Size, PLAT_SCMI_ABI_VERSION, sizeof(info));
        CloseHandle(h);
        return 1;
    }

    printf("SCMI [%d] Sensors (%u):\n", deviceIndex, info.SensorCount);
    if (info.SensorCount == 0u) {
        CloseHandle(h);
        return 0;
    }

    printf("  %-4s %-16s %-18s %-5s %-10s %-10s\n",
        "ID", "Name", "Type", "Exp", "AttrsLow", "AttrsHigh");
    for (UINT32 id = 0u; id < info.SensorCount; id++) {
        PLAT_SCMI_SENSOR_REQ req;
        PLAT_SCMI_SENSOR_DESC desc;
        req.SensorId = id;
        memset(&desc, 0, sizeof(desc));

        bytes = 0u;
        if (!DeviceIoControl(h, IOCTL_PLAT_SCMI_GET_SENSOR_DESC,
                             &req, (DWORD)sizeof(req),
                             &desc, (DWORD)sizeof(desc), &bytes, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED) {
                printf("  %-4u (Access denied (err=5): administrator privileges are required for this operation.)\n", id);
            } else {
                printf("  %-4u (IOCTL_PLAT_SCMI_GET_SENSOR_DESC failed, err=%lu)\n",
                    id, err);
            }
        } else if (bytes < sizeof(desc)) {
            printf("  %-4u (IOCTL_PLAT_SCMI_GET_SENSOR_DESC short buffer: got %lu, expected %zu)\n",
                id, bytes, sizeof(desc));
        } else {
            char name[PLAT_SCMI_NAME_MAX + 1];
            CopyFixedAscii(name, sizeof(name), desc.Name, sizeof(desc.Name));
            printf("  %-4u %-16s %2u:%-15s %-5d 0x%08X 0x%08X\n",
                desc.SensorId,
                name,
                (unsigned int)desc.SensorType,
                ScmiSensorTypeName(desc.SensorType),
                (int)desc.Exponent,
                desc.AttrsLow,
                desc.AttrsHigh);
        }
    }

    CloseHandle(h);
    return 0;
}

static int CmdScmiReadSensor(int deviceIndex, const char *sensorIdStr) {
    uint32_t sensorId = 0u;
    if (!ParseU32(sensorIdStr, 0, &sensorId)) {
        fprintf(stderr, "Invalid sensorId '%s'\n", sensorIdStr);
        return 1;
    }

    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_SCMI, "SCMI", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_SCMI_SENSOR_REQ req;
    req.SensorId = sensorId;

    // Best-effort descriptor fetch for name/type/unit
    PLAT_SCMI_SENSOR_DESC desc;
    memset(&desc, 0, sizeof(desc));
    DWORD descBytes = 0u;
    bool hasDesc = (DeviceIoControl(
        h, IOCTL_PLAT_SCMI_GET_SENSOR_DESC,
        &req, (DWORD)sizeof(req),
        &desc, (DWORD)sizeof(desc), &descBytes, NULL
    ) != FALSE) && (descBytes >= sizeof(desc));

    PLAT_SCMI_SENSOR_READING reading;
    memset(&reading, 0, sizeof(reading));
    DWORD readBytes = 0u;
    BOOL ok = DeviceIoControl(
        h, IOCTL_PLAT_SCMI_READ_SENSOR,
        &req, (DWORD)sizeof(req),
        &reading, (DWORD)sizeof(reading), &readBytes, NULL
    );
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        if (err == ERROR_ACCESS_DENIED) {
            fprintf(stderr,
                "IOCTL_PLAT_SCMI_READ_SENSOR(%u) failed: Access denied (err=5): administrator privileges are required for this operation.\n",
                sensorId);
        } else {
            fprintf(stderr, "IOCTL_PLAT_SCMI_READ_SENSOR(%u) failed (err=%lu)\n", sensorId, err);
        }
        return 1;
    }
    if (readBytes < sizeof(reading)) {
        fprintf(stderr, "IOCTL_PLAT_SCMI_READ_SENSOR(%u) short buffer (got %lu, expected %zu)\n",
            sensorId, readBytes, sizeof(reading));
        return 1;
    }

    char name[PLAT_SCMI_NAME_MAX + 1];
    if (hasDesc) {
        CopyFixedAscii(name, sizeof(name), desc.Name, sizeof(desc.Name));
        printf("SCMI [%d] Sensor %u (\"%s\", type=%u %s, exp=%d)\n",
            deviceIndex, sensorId, name,
            (unsigned int)desc.SensorType,
            ScmiSensorTypeName(desc.SensorType),
            (int)desc.Exponent);
    } else {
        printf("SCMI [%d] Sensor %u\n", deviceIndex, sensorId);
    }

    printf("  ScmiStatus : %d (%s)\n", reading.ScmiStatus, ScmiStatusName(reading.ScmiStatus));
    printf("  RawValue   : %lld (hi=0x%08X lo=0x%08X)\n",
        (long long)reading.RawValue, reading.RawHigh, reading.RawLow);
    printf("  Scaled     : ");
    PrintMilliValue(reading.ScaledMilliValue);
    printf("%s\n", hasDesc ? ScmiSensorUnit(desc.SensorType) : "");
    if (reading.HasTimestamp != 0u) {
        printf("  Timestamp  : %llu\n", (unsigned long long)reading.Timestamp);
    }

    return (reading.ScmiStatus == 0) ? 0 : 1;
}

static int CmdScmiRaw(
    int deviceIndex,
    const char *protoStr,
    const char *msgStr,
    int txArgCount,
    char **txArgs
) {
    uint8_t protoId = 0u;
    uint8_t msgId = 0u;
    if (!ParseHexByte(protoStr, &protoId) || !ParseHexByte(msgStr, &msgId)) {
        fprintf(stderr, "Invalid protocol or message hex byte (00..FF).\n");
        return 1;
    }
    if (txArgCount > (int)PLAT_SCMI_MAX_RAW_PAYLOAD) {
        fprintf(stderr, "Too many TX payload bytes (%d > max %u).\n",
            txArgCount, PLAT_SCMI_MAX_RAW_PAYLOAD);
        return 1;
    }

    PLAT_SCMI_RAW_XFER xfer;
    memset(&xfer, 0, sizeof(xfer));
    xfer.ProtocolId = protoId;
    xfer.MessageId = msgId;
    xfer.TxBytes = (UINT16)txArgCount;

    for (int i = 0; i < txArgCount; i++) {
        uint8_t b = 0u;
        if (!ParseHexByte(txArgs[i], &b)) {
            fprintf(stderr, "Invalid TX hex byte at arg %d: '%s'\n", i, txArgs[i]);
            return 1;
        }
        xfer.Payload[i] = b;
    }

    HANDLE h = OpenIndexedDevice(
        &GUID_DEVINTERFACE_PLAT_SCMI, "SCMI", deviceIndex, GENERIC_READ | GENERIC_WRITE
    );
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(
        h, IOCTL_PLAT_SCMI_RAW_XFER,
        &xfer, (DWORD)sizeof(xfer),
        &xfer, (DWORD)sizeof(xfer),
        &bytes, NULL
    );
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_SCMI_RAW_XFER", err);
        return 1;
    }
    if (bytes < sizeof(xfer)) {
        fprintf(stderr, "IOCTL_PLAT_SCMI_RAW_XFER short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(xfer));
        return 1;
    }

    uint32_t rxLen = xfer.RxBytes;
    if (rxLen > PLAT_SCMI_MAX_RAW_PAYLOAD) {
        fprintf(stderr,
            "Warning: driver reported rxBytes=%u exceeding max payload %u; clamping to %u.\n",
            rxLen, PLAT_SCMI_MAX_RAW_PAYLOAD, PLAT_SCMI_MAX_RAW_PAYLOAD);
        rxLen = PLAT_SCMI_MAX_RAW_PAYLOAD;
    }

    printf("SCMI [%d] RAW proto=0x%02X (%s) msg=0x%02X -> status=%d (%s) rxBytes=%u\n",
        deviceIndex,
        xfer.ProtocolId, ScmiProtocolName(xfer.ProtocolId),
        xfer.MessageId,
        xfer.ScmiStatus, ScmiStatusName(xfer.ScmiStatus),
        rxLen);

    if (rxLen > 0u) {
        PrintHexDump(0u, xfer.Payload, rxLen);
        if (rxLen >= 4u) {
            printf("  LE Dwords  :");
            for (uint32_t off = 0u; (off + 4u) <= rxLen; off += 4u) {
                uint32_t dw = ((uint32_t)xfer.Payload[off]) |
                              ((uint32_t)xfer.Payload[off + 1u] << 8) |
                              ((uint32_t)xfer.Payload[off + 2u] << 16) |
                              ((uint32_t)xfer.Payload[off + 3u] << 24);
                printf(" 0x%08X", dw);
            }
            printf("\n");
        }
    }

    return (xfer.ScmiStatus == 0) ? 0 : 1;
}

// ============================================================================
// Subcommands: platctl i2c {info|scan|xfer}
// ============================================================================
static int CmdI2cInfo(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_I2C, "I2C", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_I2C_INFO info;
    memset(&info, 0, sizeof(info));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_I2C_GET_INFO, NULL, 0u,
                              &info, (DWORD)sizeof(info), &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_I2C_GET_INFO", err);
        return 1;
    }
    if (bytes < sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_I2C_GET_INFO short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(info));
        return 1;
    }
    if (info.AbiVersion != PLAT_I2C_ABI_VERSION || info.Size != sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_I2C_GET_INFO ABI mismatch (ver=%u size=%u)\n",
            info.AbiVersion, info.Size);
        return 1;
    }

    char drv[PLAT_I2C_ID_STR_MAX + 1];
    char chip[PLAT_I2C_ID_STR_MAX + 1];
    char flagsStr[128];
    CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
    CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
    FormatI2cFlags(info.Flags, flagsStr, sizeof(flagsStr));

    printf("I2C [%d] %s (%s)\n", deviceIndex, drv, chip);
    printf("  ControllerUid     : %u\n", info.ControllerUid);
    printf("  InputClockHz      : %u Hz\n", info.InputClockHz);
    printf("  DefaultBusSpeedHz : %u Hz\n", info.DefaultBusSpeedHz);
    printf("  FifoDepth         : TX=%u  RX=%u\n", info.TxFifoDepth, info.RxFifoDepth);
    printf("  HardwareVersion   : 0x%08X\n", info.HardwareVersion);
    printf("  Flags             : 0x%08X (%s)\n", info.Flags, flagsStr);
    return 0;
}

static int ScanSingleI2cPath(
    const wchar_t *path,
    int deviceIndex,
    uint16_t startAddr,
    uint16_t endAddr,
    uint32_t speedHz
) {
    HANDLE h = OpenDevicePathW(path, GENERIC_READ | GENERIC_WRITE);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_I2C_SCAN_REQ req;
    memset(&req, 0, sizeof(req));
    req.AbiVersion = PLAT_I2C_ABI_VERSION;
    req.Size = (UINT32)sizeof(req);
    req.StartAddr = startAddr;
    req.EndAddr = endAddr;
    req.SpeedHz = speedHz;
    req.ProbeMode = PLAT_I2C_PROBE_READ_1B;
    req.Flags = 0u;

    PLAT_I2C_SCAN_RESULT res;
    memset(&res, 0, sizeof(res));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(
        h, IOCTL_PLAT_I2C_SCAN,
        &req, (DWORD)sizeof(req),
        &res, (DWORD)sizeof(res),
        &bytes, NULL
    );
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_I2C_SCAN", err);
        return 1;
    }
    if (bytes < sizeof(res)) {
        fprintf(stderr, "IOCTL_PLAT_I2C_SCAN short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(res));
        return 1;
    }
    if (res.AbiVersion != PLAT_I2C_ABI_VERSION || res.Size != sizeof(res)) {
        fprintf(stderr, "IOCTL_PLAT_I2C_SCAN ABI mismatch (ver=%u size=%u)\n",
            res.AbiVersion, res.Size);
        return 1;
    }

    printf("I2C [%d] Scan 0x%02X..0x%02X (speed=%u Hz, found=%u, errors=%u):\n",
        deviceIndex,
        (unsigned int)res.StartAddr, (unsigned int)res.EndAddr,
        res.SpeedHz, res.FoundCount, res.ErrorCount);

    printf("     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\n");
    for (unsigned int row = 0u; row < 8u; row++) {
        printf("%02x:", row * 16u);
        for (unsigned int col = 0u; col < 16u; col++) {
            unsigned int addr = row * 16u + col;
            uint8_t st = res.StatusPerAddr[addr];
            if (addr < res.StartAddr || addr > res.EndAddr || st == PLAT_I2C_ADDR_SKIPPED) {
                printf("   ");
            } else if (st == PLAT_I2C_ADDR_PRESENT ||
                       (st == PLAT_I2C_ADDR_NONE && PlatI2cBitmapGet(res.PresentBitmap, (uint8_t)addr))) {
                printf(" %02x", addr);
            } else if (st == PLAT_I2C_ADDR_BUS_ERROR) {
                printf(" EE");
            } else {
                printf(" --");
            }
        }
        printf("\n");
    }

    unsigned int foundListed = 0u;
    for (unsigned int addr = 0u; addr < 128u; addr++) {
        uint8_t st = res.StatusPerAddr[addr];
        if (st == PLAT_I2C_ADDR_PRESENT ||
            (st == PLAT_I2C_ADDR_NONE && PlatI2cBitmapGet(res.PresentBitmap, (uint8_t)addr))) {
            if (foundListed == 0u) {
                printf("Responding addresses:\n");
            }
            printf("  0x%02X  sample=0x%02X\n", addr, (unsigned int)res.SampleByte[addr]);
            foundListed++;
        }
    }
    if (foundListed == 0u) {
        printf("Responding addresses: (none)\n");
    }
    return 0;
}

static int CmdI2cScan(
    int deviceIndex,
    bool scanAll,
    uint32_t speedHz,
    const char *rangeStr
) {
    uint16_t startAddr = 0x03u;
    uint16_t endAddr = 0x77u;
    if (rangeStr != NULL) {
        if (!PlatParseI2cRange(rangeStr, &startAddr, &endAddr)) {
            fprintf(stderr, "Invalid I2C address range '%s' (expected START-END or ADDR within 0x00..0x7F).\n",
                rangeStr);
            return 1;
        }
    }

    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int count = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_I2C, paths, PLATCTL_MAX_DEVICES);
    if (count <= 0) {
        fprintf(stderr, "No I2C platform device found (driver not loaded or device missing).\n");
        return 1;
    }

    if (scanAll) {
        int rc = 0;
        for (int i = 0; i < count; i++) {
            if (i > 0) {
                printf("\n");
            }
            if (ScanSingleI2cPath(paths[i], i, startAddr, endAddr, speedHz) != 0) {
                rc = 1;
            }
        }
        return rc;
    }

    if (deviceIndex < 0 || deviceIndex >= count) {
        fprintf(stderr, "I2C device index %d out of range (found %d).\n", deviceIndex, count);
        return 1;
    }
    return ScanSingleI2cPath(paths[deviceIndex], deviceIndex, startAddr, endAddr, speedHz);
}

static int CmdI2cXfer(
    int deviceIndex,
    const char *addrStr,
    const char *rxLenStr,
    int txArgCount,
    char **txArgs,
    uint32_t speedHz
) {
    uint32_t addrVal = 0u;
    if (!ParseU32(addrStr, 16, &addrVal) || addrVal > 0x3FFu) {
        fprintf(stderr, "Invalid I2C hex address '%s' (expected 0x00..0x7F or 10-bit 0x000..0x3FF).\n",
            addrStr);
        return 1;
    }
    uint32_t rxLen = 0u;
    if (!ParseU32(rxLenStr, 0, &rxLen) || rxLen > PLAT_I2C_MAX_XFER_BYTES) {
        fprintf(stderr, "Invalid RX length '%s' (must be 0..%u).\n",
            rxLenStr, PLAT_I2C_MAX_XFER_BYTES);
        return 1;
    }
    if (txArgCount > (int)PLAT_I2C_MAX_XFER_BYTES) {
        fprintf(stderr, "Too many TX bytes (%d > max %u).\n",
            txArgCount, PLAT_I2C_MAX_XFER_BYTES);
        return 1;
    }
    if (txArgCount == 0 && rxLen == 0u) {
        fprintf(stderr, "I2C transfer requires at least one TX byte or non-zero rxLen.\n");
        return 1;
    }

    PLAT_I2C_XFER xfer;
    memset(&xfer, 0, sizeof(xfer));
    xfer.AbiVersion = PLAT_I2C_ABI_VERSION;
    xfer.Size = (UINT32)sizeof(xfer);
    xfer.Address = (UINT16)addrVal;
    xfer.TxBytes = (UINT16)txArgCount;
    xfer.RxBytes = (UINT16)rxLen;
    xfer.Flags = (addrVal > 0x7Fu) ? (UINT16)PLAT_I2C_XFER_FLAG_10BIT : 0u;
    xfer.SpeedHz = speedHz;

    for (int i = 0; i < txArgCount; i++) {
        uint8_t b = 0u;
        if (!ParseHexByte(txArgs[i], &b)) {
            fprintf(stderr, "Invalid TX hex byte at arg %d: '%s'\n", i, txArgs[i]);
            return 1;
        }
        xfer.TxData[i] = b;
    }

    HANDLE h = OpenIndexedDevice(
        &GUID_DEVINTERFACE_PLAT_I2C, "I2C", deviceIndex, GENERIC_READ | GENERIC_WRITE
    );
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(
        h, IOCTL_PLAT_I2C_XFER,
        &xfer, (DWORD)sizeof(xfer),
        &xfer, (DWORD)sizeof(xfer),
        &bytes, NULL
    );
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_I2C_XFER", err);
        return 1;
    }
    if (bytes < sizeof(xfer)) {
        fprintf(stderr, "IOCTL_PLAT_I2C_XFER short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(xfer));
        return 1;
    }
    if (xfer.AbiVersion != PLAT_I2C_ABI_VERSION || xfer.Size != sizeof(xfer)) {
        fprintf(stderr, "IOCTL_PLAT_I2C_XFER ABI mismatch (ver=%u size=%u)\n",
            xfer.AbiVersion, xfer.Size);
        return 1;
    }

    uint32_t outRxLen = xfer.RxBytes;
    if (outRxLen > PLAT_I2C_MAX_XFER_BYTES) {
        outRxLen = PLAT_I2C_MAX_XFER_BYTES;
    }

    printf("I2C [%d] XFER addr=0x%02X tx=%u rx=%u speed=%u Hz status=0x%08X\n",
        deviceIndex,
        (unsigned int)xfer.Address,
        (unsigned int)xfer.TxBytes,
        outRxLen,
        xfer.SpeedHz,
        (unsigned int)xfer.TransferStatus);

    if (txArgCount > 0) {
        printf("TX (%d B):\n", txArgCount);
        PrintHexDump(0u, xfer.TxData, (uint32_t)txArgCount);
    }
    if (outRxLen > 0u) {
        printf("RX (%u B):\n", outRxLen);
        PrintHexDump(0u, xfer.RxData, outRxLen);
    }

    return (xfer.TransferStatus == 0) ? 0 : 1;
}

// ============================================================================
// Subcommands: platctl spi {info|scan|xfer}
// ============================================================================
static int CmdSpiInfo(int deviceIndex) {
    HANDLE h = OpenIndexedDevice(&GUID_DEVINTERFACE_PLAT_SPI, "SPI", deviceIndex, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_SPI_INFO info;
    memset(&info, 0, sizeof(info));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_PLAT_SPI_GET_INFO, NULL, 0u,
                              &info, (DWORD)sizeof(info), &bytes, NULL);
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_SPI_GET_INFO", err);
        return 1;
    }
    if (bytes < sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SPI_GET_INFO short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(info));
        return 1;
    }
    if (info.AbiVersion != PLAT_SPI_ABI_VERSION || info.Size != sizeof(info)) {
        fprintf(stderr, "IOCTL_PLAT_SPI_GET_INFO ABI mismatch (ver=%u size=%u)\n",
            info.AbiVersion, info.Size);
        return 1;
    }

    char drv[PLAT_SPI_ID_STR_MAX + 1];
    char chip[PLAT_SPI_ID_STR_MAX + 1];
    char flagsStr[128];
    CopyFixedAscii(drv, sizeof(drv), info.DriverName, sizeof(info.DriverName));
    CopyFixedAscii(chip, sizeof(chip), info.ChipName, sizeof(info.ChipName));
    FormatSpiFlags(info.Flags, flagsStr, sizeof(flagsStr));

    printf("SPI [%d] %s (%s)\n", deviceIndex, drv, chip);
    printf("  ControllerUid   : %u\n", info.ControllerUid);
    printf("  InputClockHz    : %u Hz\n", info.InputClockHz);
    printf("  SpeedRangeHz    : %u .. %u Hz\n", info.MinSpeedHz, info.MaxSpeedHz);
    printf("  FifoDepth       : %u\n", info.FifoDepth);
    printf("  ChipSelects     : total=%u  gpio=%u\n", info.NumCs, info.GpioCsCount);
    printf("  HardwareVersion : 0x%08X\n", info.HardwareVersion);
    printf("  Flags           : 0x%08X (%s)\n", info.Flags, flagsStr);
    return 0;
}

static int ScanSingleSpiPath(
    const wchar_t *path,
    int deviceIndex,
    uint32_t startCs,
    uint32_t endCs,
    uint32_t speedHz,
    uint8_t spiMode
) {
    HANDLE h = OpenDevicePathW(path, GENERIC_READ | GENERIC_WRITE);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    PLAT_SPI_SCAN_REQ req;
    memset(&req, 0, sizeof(req));
    req.AbiVersion = PLAT_SPI_ABI_VERSION;
    req.Size = (UINT32)sizeof(req);
    req.StartCs = startCs;
    req.EndCs = endCs;
    req.SpeedHz = speedHz;
    req.SpiMode = spiMode;
    req.CustomTxLen = 0u;
    req.Flags = 0u;

    PLAT_SPI_SCAN_RESULT res;
    memset(&res, 0, sizeof(res));
    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(
        h, IOCTL_PLAT_SPI_SCAN,
        &req, (DWORD)sizeof(req),
        &res, (DWORD)sizeof(res),
        &bytes, NULL
    );
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_SPI_SCAN", err);
        return 1;
    }
    if (bytes < sizeof(res)) {
        fprintf(stderr, "IOCTL_PLAT_SPI_SCAN short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(res));
        return 1;
    }
    if (res.AbiVersion != PLAT_SPI_ABI_VERSION || res.Size != sizeof(res)) {
        fprintf(stderr, "IOCTL_PLAT_SPI_SCAN ABI mismatch (ver=%u size=%u)\n",
            res.AbiVersion, res.Size);
        return 1;
    }

    uint32_t entryCount = res.EntryCount;
    if (entryCount > PLAT_SPI_MAX_SCAN_CS) {
        entryCount = PLAT_SPI_MAX_SCAN_CS;
    }

    uint32_t actualStartCs = (entryCount > 0u) ? res.Entries[0].ChipSelect : startCs;
    uint32_t actualEndCs = (entryCount > 0u) ? res.Entries[entryCount - 1u].ChipSelect : endCs;

    printf("SPI [%d] Scan CS %u..%u (entries=%u, active=%u):\n",
        deviceIndex, actualStartCs, actualEndCs, entryCount, res.ActiveCount);

    if (entryCount == 0u) {
        printf("  (no chip selects probed)\n");
        return 0;
    }

    printf("  %-3s %-7s %-10s %-4s %-8s %-36s %-11s\n",
        "CS", "Type", "SpeedHz", "Mode", "MISO", "JEDEC ID (Vendor)", "Status(05)");

    for (uint32_t i = 0u; i < entryCount; i++) {
        const PLAT_SPI_SCAN_ENTRY *e = &res.Entries[i];
        if ((e->Flags & PLAT_SPI_CS_FLAG_VALID) == 0u) {
            continue;
        }

        const char *csType = ((e->Flags & PLAT_SPI_CS_FLAG_GPIO_CS) != 0u) ? "GPIO" : "Native";
        const char *misoState = "IDLE";
        if (e->ProbeStatus != 0) {
            misoState = "ERROR";
        } else if ((e->Flags & PLAT_SPI_CS_FLAG_MISO_ACTIVE) != 0u) {
            misoState = "ACTIVE";
        } else if ((e->Flags & PLAT_SPI_CS_FLAG_MISO_ALL_FF) != 0u) {
            misoState = "ALL_FF";
        } else if ((e->Flags & PLAT_SPI_CS_FLAG_MISO_ALL_00) != 0u) {
            misoState = "ALL_00";
        }

        char jedecStr[64];
        if ((e->Flags & PLAT_SPI_CS_FLAG_JEDEC_VALID) != 0u) {
            snprintf(jedecStr, sizeof(jedecStr),
                "%02X %02X %02X %02X %02X %02X (%s)",
                (unsigned int)e->JedecId[0], (unsigned int)e->JedecId[1],
                (unsigned int)e->JedecId[2], (unsigned int)e->JedecId[3],
                (unsigned int)e->JedecId[4], (unsigned int)e->JedecId[5],
                PlatSpiJedecVendorName(e->JedecId[0]));
        } else {
            snprintf(jedecStr, sizeof(jedecStr),
                "%02X %02X %02X %02X %02X %02X (-)",
                (unsigned int)e->JedecId[0], (unsigned int)e->JedecId[1],
                (unsigned int)e->JedecId[2], (unsigned int)e->JedecId[3],
                (unsigned int)e->JedecId[4], (unsigned int)e->JedecId[5]);
        }

        printf("  %-3u %-7s %-10u %-4u %-8s %-36s %02X %02X %02X %02X\n",
            e->ChipSelect,
            csType,
            e->SpeedHz,
            (unsigned int)e->SpiMode,
            misoState,
            jedecStr,
            (unsigned int)e->StatusRx[0], (unsigned int)e->StatusRx[1],
            (unsigned int)e->StatusRx[2], (unsigned int)e->StatusRx[3]);
    }

    return 0;
}

static int CmdSpiScan(
    int deviceIndex,
    bool scanAll,
    uint32_t speedHz,
    uint8_t spiMode,
    const char *csRangeStr
) {
    uint32_t startCs = 0u;
    uint32_t endCs = PLAT_SPI_MAX_SCAN_CS - 1u;
    if (csRangeStr != NULL) {
        if (!PlatParseCsRange(csRangeStr, &startCs, &endCs)) {
            fprintf(stderr, "Invalid CS range '%s' (expected START-END or CS within 0..%u).\n",
                csRangeStr, PLAT_SPI_MAX_SCAN_CS - 1u);
            return 1;
        }
    }

    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int count = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_SPI, paths, PLATCTL_MAX_DEVICES);
    if (count <= 0) {
        fprintf(stderr, "No SPI platform device found (driver not loaded or device missing).\n");
        return 1;
    }

    if (scanAll) {
        int rc = 0;
        for (int i = 0; i < count; i++) {
            if (i > 0) {
                printf("\n");
            }
            if (ScanSingleSpiPath(paths[i], i, startCs, endCs, speedHz, spiMode) != 0) {
                rc = 1;
            }
        }
        return rc;
    }

    if (deviceIndex < 0 || deviceIndex >= count) {
        fprintf(stderr, "SPI device index %d out of range (found %d).\n", deviceIndex, count);
        return 1;
    }
    return ScanSingleSpiPath(paths[deviceIndex], deviceIndex, startCs, endCs, speedHz, spiMode);
}

static int CmdSpiXfer(
    int deviceIndex,
    const char *csStr,
    int txArgCount,
    char **txArgs,
    uint32_t speedHz,
    uint8_t spiMode
) {
    uint32_t cs = 0u;
    if (!ParseU32(csStr, 0, &cs)) {
        fprintf(stderr, "Invalid chip select '%s'\n", csStr);
        return 1;
    }
    if (txArgCount <= 0 || txArgCount > (int)PLAT_SPI_MAX_XFER_BYTES) {
        fprintf(stderr, "SPI transfer requires 1..%u TX hex bytes (got %d).\n",
            PLAT_SPI_MAX_XFER_BYTES, txArgCount);
        return 1;
    }

    PLAT_SPI_XFER xfer;
    memset(&xfer, 0, sizeof(xfer));
    xfer.AbiVersion = PLAT_SPI_ABI_VERSION;
    xfer.Size = (UINT32)sizeof(xfer);
    xfer.ChipSelect = cs;
    xfer.SpeedHz = speedHz;
    xfer.SpiMode = spiMode;
    xfer.BitsPerWord = 8u;
    xfer.Length = (UINT16)txArgCount;
    xfer.Flags = 0u;

    for (int i = 0; i < txArgCount; i++) {
        uint8_t b = 0u;
        if (!ParseHexByte(txArgs[i], &b)) {
            fprintf(stderr, "Invalid TX hex byte at arg %d: '%s'\n", i, txArgs[i]);
            return 1;
        }
        xfer.TxData[i] = b;
    }

    HANDLE h = OpenIndexedDevice(
        &GUID_DEVINTERFACE_PLAT_SPI, "SPI", deviceIndex, GENERIC_READ | GENERIC_WRITE
    );
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    DWORD bytes = 0u;
    BOOL ok = DeviceIoControl(
        h, IOCTL_PLAT_SPI_XFER,
        &xfer, (DWORD)sizeof(xfer),
        &xfer, (DWORD)sizeof(xfer),
        &bytes, NULL
    );
    DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);

    if (!ok) {
        PrintIoctlError("IOCTL_PLAT_SPI_XFER", err);
        return 1;
    }
    if (bytes < sizeof(xfer)) {
        fprintf(stderr, "IOCTL_PLAT_SPI_XFER short buffer (got %lu, expected %zu)\n",
            bytes, sizeof(xfer));
        return 1;
    }
    if (xfer.AbiVersion != PLAT_SPI_ABI_VERSION || xfer.Size != sizeof(xfer)) {
        fprintf(stderr, "IOCTL_PLAT_SPI_XFER ABI mismatch (ver=%u size=%u)\n",
            xfer.AbiVersion, xfer.Size);
        return 1;
    }

    uint32_t xferLen = xfer.Length;
    if (xferLen > PLAT_SPI_MAX_XFER_BYTES) {
        xferLen = PLAT_SPI_MAX_XFER_BYTES;
    }

    printf("SPI [%d] XFER cs=%u len=%u speed=%u Hz mode=%u status=0x%08X\n",
        deviceIndex,
        xfer.ChipSelect,
        xferLen,
        xfer.SpeedHz,
        (unsigned int)xfer.SpiMode,
        (unsigned int)xfer.TransferStatus);

    if (xferLen > 0u) {
        printf("TX (%u B):\n", xferLen);
        PrintHexDump(0u, xfer.TxData, xferLen);
        printf("RX (%u B):\n", xferLen);
        PrintHexDump(0u, xfer.RxData, xferLen);
    }

    return (xfer.TransferStatus == 0) ? 0 : 1;
}

// ============================================================================
// Shared I2C EEPROM / file helpers for platctl spd & platctl sfp
// ============================================================================
static bool QueryI2cControllerUid(HANDLE h, UINT32 *outUid) {
    if (outUid == NULL) {
        return false;
    }
    PLAT_I2C_INFO info;
    memset(&info, 0, sizeof(info));
    DWORD bytes = 0u;
    if (!DeviceIoControl(h, IOCTL_PLAT_I2C_GET_INFO, NULL, 0u,
                         &info, (DWORD)sizeof(info), &bytes, NULL)) {
        return false;
    }
    if (bytes < sizeof(info) ||
        info.AbiVersion != PLAT_I2C_ABI_VERSION ||
        info.Size != sizeof(info)) {
        return false;
    }
    *outUid = info.ControllerUid;
    return true;
}

static bool I2cXferRaw(
    HANDLE h,
    uint16_t addr,
    uint32_t speedHz,
    const uint8_t *txBuf,
    uint16_t txLen,
    uint8_t *rxBuf,
    uint16_t rxLen,
    DWORD *outWinErr,
    INT32 *outXferStatus
) {
    if (outWinErr != NULL) {
        *outWinErr = ERROR_SUCCESS;
    }
    if (outXferStatus != NULL) {
        *outXferStatus = 0;
    }
    if (txLen > PLAT_I2C_MAX_XFER_BYTES || rxLen > PLAT_I2C_MAX_XFER_BYTES) {
        if (outWinErr != NULL) {
            *outWinErr = ERROR_INVALID_PARAMETER;
        }
        return false;
    }

    PLAT_I2C_XFER xfer;
    memset(&xfer, 0, sizeof(xfer));
    xfer.AbiVersion = PLAT_I2C_ABI_VERSION;
    xfer.Size = (UINT32)sizeof(xfer);
    xfer.Address = addr;
    xfer.TxBytes = txLen;
    xfer.RxBytes = rxLen;
    xfer.Flags = (addr > 0x7Fu) ? (UINT16)PLAT_I2C_XFER_FLAG_10BIT : 0u;
    xfer.SpeedHz = speedHz;
    if (txLen > 0u && txBuf != NULL) {
        memcpy(xfer.TxData, txBuf, txLen);
    }

    DWORD bytes = 0u;
    if (!DeviceIoControl(h, IOCTL_PLAT_I2C_XFER,
                         &xfer, (DWORD)sizeof(xfer),
                         &xfer, (DWORD)sizeof(xfer),
                         &bytes, NULL)) {
        if (outWinErr != NULL) {
            *outWinErr = GetLastError();
        }
        return false;
    }
    if (bytes < sizeof(xfer) ||
        xfer.AbiVersion != PLAT_I2C_ABI_VERSION ||
        xfer.Size != sizeof(xfer)) {
        if (outWinErr != NULL) {
            *outWinErr = ERROR_BAD_LENGTH;
        }
        return false;
    }
    if (outXferStatus != NULL) {
        *outXferStatus = xfer.TransferStatus;
    }
    if (xfer.TransferStatus != 0 || xfer.RxBytes < rxLen) {
        return false;
    }
    if (rxLen > 0u && rxBuf != NULL) {
        memcpy(rxBuf, xfer.RxData, rxLen);
    }
    return true;
}

static bool I2cReadEeprom256(
    HANDLE h,
    uint16_t addr,
    uint32_t speedHz,
    uint8_t outBuf[256],
    uint32_t *outFailedOffset,
    DWORD *outWinErr,
    INT32 *outXferStatus
) {
    if (outFailedOffset != NULL) {
        *outFailedOffset = 0u;
    }
    for (uint32_t off = 0u; off < 256u; off += PLAT_I2C_MAX_XFER_BYTES) {
        uint8_t regOff = (uint8_t)off;
        if (!I2cXferRaw(h, addr, speedHz,
                        &regOff, 1u,
                        &outBuf[off], (uint16_t)PLAT_I2C_MAX_XFER_BYTES,
                        outWinErr, outXferStatus)) {
            if (outFailedOffset != NULL) {
                *outFailedOffset = off;
            }
            return false;
        }
    }
    return true;
}

static bool I2cWriteSingleByte(
    HANDLE h,
    uint16_t addr,
    uint32_t speedHz,
    uint8_t val,
    DWORD *outWinErr,
    INT32 *outXferStatus
) {
    return I2cXferRaw(h, addr, speedHz, &val, 1u, NULL, 0u, outWinErr, outXferStatus);
}

static bool WriteBinaryFile(const char *path, const uint8_t *data, size_t len) {
    FILE *fp = NULL;
    errno_t fErr = fopen_s(&fp, path, "wb");
    if (fErr != 0 || fp == NULL) {
        fprintf(stderr, "Failed to open '%s' for writing (errno=%d)\n", path, (int)fErr);
        return false;
    }
    size_t written = fwrite(data, 1u, len, fp);
    int closeRc = fclose(fp);
    if (written != len || closeRc != 0) {
        fprintf(stderr, "Failed writing %zu bytes to '%s'\n", len, path);
        return false;
    }
    return true;
}

// ============================================================================
// Subcommand: platctl spd [-i N] [--addr HEX] [--dump FILE] [--speed HZ]
// ============================================================================
static void PrintSpdSummary(
    int busIndex,
    bool hasUid,
    UINT32 uid,
    uint16_t addr,
    const PLAT_SPD_INFO *spd
) {
    const char *dramName = PlatSpdDramTypeName(spd->DramType);
    const char *modName = PlatSpdModuleTypeName(spd->DramType, spd->ModuleTypeCode);

    if (hasUid) {
        printf("SPD I2C [%d] (uid=%u) addr=0x%02X: %s %s (SPD rev %u.%u)\n",
            busIndex, uid, (unsigned int)addr, dramName, modName,
            (unsigned int)spd->SpdRevMajor, (unsigned int)spd->SpdRevMinor);
    } else {
        printf("SPD I2C [%d] addr=0x%02X: %s %s (SPD rev %u.%u)\n",
            busIndex, (unsigned int)addr, dramName, modName,
            (unsigned int)spd->SpdRevMajor, (unsigned int)spd->SpdRevMinor);
    }

    if (spd->TotalCapacityMiB >= 1024u && (spd->TotalCapacityMiB % 1024u) == 0u) {
        printf("  Capacity         : %u GiB (%u MiB)\n",
            spd->TotalCapacityMiB / 1024u, spd->TotalCapacityMiB);
    } else {
        printf("  Capacity         : %u MiB\n", spd->TotalCapacityMiB);
    }

    printf("  Organization     : %uRx%u, %u-bit bus (%s%u-bit), die=%u Mb",
        spd->Ranks,
        spd->DeviceWidth,
        spd->PrimaryBusWidth,
        spd->HasEcc ? "ECC +" : "Non-ECC, ",
        spd->HasEcc ? spd->EccBits : spd->PrimaryBusWidth,
        spd->DieDensityMb);
    if (spd->DieCount > 1u) {
        printf(", %uH 3DS", spd->DieCount);
    }
    printf("\n");

    printf("  Speed            : %s-%u (tCKmin=%d ps)\n",
        dramName, spd->DataRateMTs, spd->TCkMinPs);
    printf("  Timings          : CL%u-%u-%u-%u (tAA=%d ps, tRCD=%d ps, tRP=%d ps, tRAS=%d ps)\n",
        spd->ClCycles, spd->TRcdCycles, spd->TRpCycles, spd->TRasCycles,
        spd->TAaMinPs, spd->TRcdMinPs, spd->TRpMinPs, spd->TRasMinPs);

    printf("  Voltage          : ");
    if (spd->VoltageMilliV > 0u) {
        PrintMilliValue((int64_t)spd->VoltageMilliV);
        printf(" V\n");
    } else {
        printf("Unknown\n");
    }

    printf("  Thermal Sensor   : %s\n", spd->HasThermalSensor ? "Present" : "Not present");

    printf("  CRC16            : Block0=%s (0x%04X)",
        spd->Block0CrcOk ? "OK" : "FAIL", (unsigned int)spd->Block0CrcStored);
    if (spd->HasBlock1Crc) {
        printf("  Block1=%s (0x%04X)",
            spd->Block1CrcOk ? "OK" : "FAIL", (unsigned int)spd->Block1CrcStored);
    }
    printf("\n");

    if (spd->HasPage1) {
        printf("  Module Mfr       : %s (bank=%u, id=0x%02X)\n",
            PlatSpdJep106Name(spd->ModuleMfrBank, spd->ModuleMfrId),
            (unsigned int)spd->ModuleMfrBank, (unsigned int)spd->ModuleMfrId);
        printf("  DRAM Mfr         : %s (bank=%u, id=0x%02X)\n",
            PlatSpdJep106Name(spd->DramMfrBank, spd->DramMfrId),
            (unsigned int)spd->DramMfrBank, (unsigned int)spd->DramMfrId);
        printf("  Part Number      : %s\n",
            (spd->PartNumber[0] != '\0') ? spd->PartNumber : "(empty)");
        printf("  Serial Number    : %s\n", spd->SerialNumber);
        if (spd->HasMfgDate) {
            printf("  Mfg Date         : %04u-W%02u\n",
                (unsigned int)spd->MfgYear, (unsigned int)spd->MfgWeek);
        } else {
            printf("  Mfg Date         : N/A\n");
        }
    }
}

static void ExplainInvalidSpd(int busIndex, uint16_t addr, const uint8_t page0[256]) {
    if (PlatSpiBufferIsAllByte(page0, 256u, 0xFFu)) {
        fprintf(stderr, "I2C [%d] addr=0x%02X: not valid SPD (all 0xFF blank EEPROM).\n",
            busIndex, (unsigned int)addr);
    } else if (PlatSpiBufferIsAllByte(page0, 256u, 0x00u)) {
        fprintf(stderr, "I2C [%d] addr=0x%02X: not valid SPD (all 0x00).\n",
            busIndex, (unsigned int)addr);
    } else if (PlatSfpLooksValid(page0, 256u)) {
        fprintf(stderr, "I2C [%d] addr=0x%02X: not valid SPD (detected SFF/SFP EEPROM; use 'platctl sfp').\n",
            busIndex, (unsigned int)addr);
    } else if (page0[2] == PLAT_SPD_DRAM_DDR4) {
        uint16_t calc = PlatSpdCrc16(page0, 126u);
        uint16_t stored = PlatSpdReadLe16(&page0[126]);
        fprintf(stderr,
            "I2C [%d] addr=0x%02X: invalid DDR4 SPD (byte0=0x%02X modType=0x%02X crc=0x%04X expected=0x%04X).\n",
            busIndex, (unsigned int)addr,
            (unsigned int)page0[0], (unsigned int)(page0[3] & 0x0Fu),
            (unsigned int)stored, (unsigned int)calc);
    } else if (page0[2] == PLAT_SPD_DRAM_DDR3) {
        size_t crcLen = ((page0[0] & 0x80u) != 0u) ? 117u : 126u;
        uint16_t calc = PlatSpdCrc16(page0, crcLen);
        uint16_t stored = PlatSpdReadLe16(&page0[126]);
        fprintf(stderr,
            "I2C [%d] addr=0x%02X: invalid DDR3 SPD (modType=0x%02X crc=0x%04X expected=0x%04X).\n",
            busIndex, (unsigned int)addr,
            (unsigned int)(page0[3] & 0x0Fu),
            (unsigned int)stored, (unsigned int)calc);
    } else {
        fprintf(stderr,
            "I2C [%d] addr=0x%02X: not valid SPD (byte2=0x%02X, expected 0x0C DDR4 or 0x0B DDR3).\n",
            busIndex, (unsigned int)addr, (unsigned int)page0[2]);
    }
}

static int CmdSpd(
    int deviceIndex,
    bool hasIndex,
    bool hasAddr,
    uint16_t targetAddr,
    uint32_t speedHz,
    const char *dumpPath
) {
    if (hasAddr && !PlatSpdIsAllowedAddr(targetAddr)) {
        fprintf(stderr,
            "Invalid SPD I2C address 0x%02X: must be in JEDEC SPD range 0x50..0x57 (EE1004 write-protect/page addresses are blocked).\n",
            (unsigned int)targetAddr);
        return 1;
    }

    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int count = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_I2C, paths, PLATCTL_MAX_DEVICES);
    if (count <= 0) {
        fprintf(stderr, "No I2C platform device found (driver not loaded or device missing).\n");
        return 1;
    }

    int startBus = 0;
    int endBus = count - 1;
    if (hasIndex) {
        if (deviceIndex < 0 || deviceIndex >= count) {
            fprintf(stderr, "I2C device index %d out of range (found %d).\n", deviceIndex, count);
            return 1;
        }
        startBus = deviceIndex;
        endBus = deviceIndex;
    }

    uint16_t startAddr = hasAddr ? targetAddr : (uint16_t)PLAT_SPD_ADDR_MIN;
    uint16_t endAddr = hasAddr ? targetAddr : (uint16_t)PLAT_SPD_ADDR_MAX;

    int matchedCount = 0;
    bool dumpAttempted = false;
    bool hadError = false;

    for (int busIdx = startBus; busIdx <= endBus; busIdx++) {
        HANDLE h = OpenDevicePathW(paths[busIdx], GENERIC_READ | GENERIC_WRITE);
        if (h == INVALID_HANDLE_VALUE) {
            hadError = true;
            continue;
        }

        UINT32 uid = 0u;
        bool hasUid = QueryI2cControllerUid(h, &uid);

        for (uint16_t addr = startAddr; addr <= endAddr; addr++) {
            uint8_t raw[PLAT_SPD_DDR4_SIZE];
            memset(raw, 0, sizeof(raw));

            uint32_t failedOff = 0u;
            DWORD winErr = ERROR_SUCCESS;
            INT32 xferStatus = 0;
            if (!I2cReadEeprom256(h, addr, speedHz, raw, &failedOff, &winErr, &xferStatus)) {
                if (winErr == ERROR_ACCESS_DENIED) {
                    PrintIoctlError("IOCTL_PLAT_I2C_XFER", winErr);
                    hadError = true;
                    break;
                }
                if (hasAddr && hasIndex) {
                    fprintf(stderr,
                        "I2C [%d] addr=0x%02X: read failed at offset 0x%02X (winErr=%lu status=0x%08X).\n",
                        busIdx, (unsigned int)addr, failedOff, winErr, (unsigned int)xferStatus);
                    hadError = true;
                }
                continue;
            }

            if (!PlatSpdLooksValid(raw, PLAT_SPD_DDR3_SIZE)) {
                if (hasAddr && hasIndex) {
                    ExplainInvalidSpd(busIdx, addr, raw);
                    hadError = true;
                }
                continue;
            }

            size_t totalLen = PLAT_SPD_DDR3_SIZE;
            if (raw[2] == PLAT_SPD_DRAM_DDR4) {
                DWORD p1WinErr = ERROR_SUCCESS;
                INT32 p1Status = 0;
                uint32_t p1FailedOff = 0u;
                bool page1Ok = false;

                // Switch EE1004 to Page 1 (SPA1 = 0x37); NEVER write to 0x30..0x35!
                bool spa1Acked = I2cWriteSingleByte(
                    h, PLAT_SPD_EE1004_SPA1, speedHz, 0x00u, &p1WinErr, &p1Status
                );
                if (spa1Acked) {
                    page1Ok = I2cReadEeprom256(
                        h, addr, speedHz, &raw[256], &p1FailedOff, &p1WinErr, &p1Status
                    );
                }

                // UNCONDITIONALLY restore EE1004 Page 0 (SPA0 = 0x36) defensively
                DWORD spa0WinErr = ERROR_SUCCESS;
                INT32 spa0Status = 0;
                bool spa0Ok = I2cWriteSingleByte(
                    h, PLAT_SPD_EE1004_SPA0, speedHz, 0x00u, &spa0WinErr, &spa0Status
                );
                if (!spa0Ok && spa1Acked) {
                    fprintf(stderr,
                        "Warning: failed to restore EE1004 Page 0 (0x36) on I2C [%d] (winErr=%lu status=0x%08X).\n",
                        busIdx, spa0WinErr, (unsigned int)spa0Status);
                }

                if (page1Ok) {
                    totalLen = PLAT_SPD_DDR4_SIZE;
                } else {
                    fprintf(stderr,
                        "Warning: I2C [%d] addr=0x%02X DDR4 Page 1 read failed (off=0x%02X winErr=%lu status=0x%08X); decoding Page 0 only.\n",
                        busIdx, (unsigned int)addr, p1FailedOff, p1WinErr, (unsigned int)p1Status);
                }
            }

            PLAT_SPD_INFO spd;
            if (!PlatSpdParse(raw, totalLen, &spd)) {
                if (hasAddr) {
                    fprintf(stderr, "I2C [%d] addr=0x%02X: failed to parse SPD fields.\n",
                        busIdx, (unsigned int)addr);
                    hadError = true;
                }
                continue;
            }

            if (matchedCount > 0) {
                printf("\n");
            }
            PrintSpdSummary(busIdx, hasUid, uid, addr, &spd);
            matchedCount++;

            if (dumpPath != NULL) {
                if (!dumpAttempted) {
                    dumpAttempted = true;
                    if (WriteBinaryFile(dumpPath, raw, totalLen)) {
                        printf("  Dumped           : %zu bytes -> '%s'\n", totalLen, dumpPath);
                    } else {
                        hadError = true;
                    }
                } else {
                    fprintf(stderr,
                        "Warning: multiple SPD DIMMs matched; only the first was written to '%s' (use -i N --addr HEX to select one).\n",
                        dumpPath);
                }
            }
        }

        CloseHandle(h);
    }

    if (matchedCount == 0) {
        if (hasAddr && !hasIndex && !hadError) {
            fprintf(stderr, "No valid SPD DIMM found at addr=0x%02X across %d I2C controller(s).\n",
                (unsigned int)targetAddr, (endBus - startBus) + 1);
            hadError = true;
        } else if (!hasAddr && !hadError) {
            printf("No valid SPD DIMMs found across %d I2C controller(s).\n",
                (endBus - startBus) + 1);
        }
        if (dumpPath != NULL) {
            fprintf(stderr, "Dump file '%s' was not written (no valid SPD found).\n", dumpPath);
            return 1;
        }
        return hadError ? 1 : 0;
    }

    return hadError ? 1 : 0;
}

// ============================================================================
// Subcommand: platctl sfp [-i N] [--addr HEX] [--dump FILE] [--speed HZ]
// ============================================================================
static void PrintSfpOpticalPower(const char *label, uint32_t tenthUw, int32_t milliDbm) {
    printf("  %-16s : %u.%04u mW (", label, tenthUw / 10000u, tenthUw % 10000u);
    if (milliDbm == PLAT_SFP_DBM_NEG_INF) {
        printf("-inf dBm)\n");
    } else {
        PrintMilliValue((int64_t)milliDbm);
        printf(" dBm)\n");
    }
}

static void PrintSfpSummary(
    int busIndex,
    bool hasUid,
    UINT32 uid,
    uint16_t addr,
    const PLAT_SFP_INFO *sfp,
    bool a2ReadAttempted,
    bool a2ReadOk
) {
    if (hasUid) {
        printf("SFP I2C [%d] (uid=%u) addr=0x%02X: %s (%s)\n",
            busIndex, uid, (unsigned int)addr,
            PlatSfpIdentifierName(sfp->Identifier),
            PlatSfpConnectorName(sfp->Connector));
    } else {
        printf("SFP I2C [%d] addr=0x%02X: %s (%s)\n",
            busIndex, (unsigned int)addr,
            PlatSfpIdentifierName(sfp->Identifier),
            PlatSfpConnectorName(sfp->Connector));
    }

    printf("  Identifier       : 0x%02X (%s)\n",
        (unsigned int)sfp->Identifier, PlatSfpIdentifierName(sfp->Identifier));
    printf("  Connector        : 0x%02X (%s)\n",
        (unsigned int)sfp->Connector, PlatSfpConnectorName(sfp->Connector));

    if (sfp->NominalBitrateMbps > 0u) {
        printf("  Nominal Speed    : %u Mbps%s\n",
            sfp->NominalBitrateMbps, sfp->IsQsfp ? " (per lane)" : "");
    } else {
        printf("  Nominal Speed    : Unspecified\n");
    }

    char compStr[128];
    PlatSfpFormatCompliance(sfp, compStr, sizeof(compStr));
    printf("  Compliance       : %s\n", compStr);

    printf("  Cable/Length     : ");
    bool printedLen = false;
    if (sfp->LengthCopperM > 0u) {
        printf("Copper %u m", (unsigned int)sfp->LengthCopperM);
        printedLen = true;
    }
    if (sfp->LengthSmfKm > 0u) {
        printf("%sSMF %u km", printedLen ? ", " : "", (unsigned int)sfp->LengthSmfKm);
        printedLen = true;
    } else if (sfp->LengthSmf100m > 0u) {
        printf("%sSMF %u m", printedLen ? ", " : "", (unsigned int)sfp->LengthSmf100m * 100u);
        printedLen = true;
    }
    if (sfp->LengthOm4M > 0u) {
        printf("%sOM4 %u m", printedLen ? ", " : "", (unsigned int)sfp->LengthOm4M);
        printedLen = true;
    }
    if (sfp->LengthOm3_10m > 0u) {
        printf("%sOM3 %u m", printedLen ? ", " : "", (unsigned int)sfp->LengthOm3_10m * 10u);
        printedLen = true;
    }
    if (sfp->LengthOm2_10m > 0u) {
        printf("%sOM2 %u m", printedLen ? ", " : "", (unsigned int)sfp->LengthOm2_10m * 10u);
        printedLen = true;
    }
    if (sfp->LengthOm1_10m > 0u) {
        printf("%sOM1 %u m", printedLen ? ", " : "", (unsigned int)sfp->LengthOm1_10m * 10u);
        printedLen = true;
    }
    if (!printedLen) {
        printf("Unspecified");
    }
    printf("\n");

    if (sfp->IsCopper) {
        printf("  Wavelength       : %s\n",
            sfp->IsActiveCable ? "N/A (Copper/Active Cable)" : "N/A (Copper)");
    } else if (sfp->WavelengthNm > 0u) {
        printf("  Wavelength       : %u nm\n", (unsigned int)sfp->WavelengthNm);
    } else {
        printf("  Wavelength       : Unspecified\n");
    }

    printf("  Vendor           : %s (OUI %02X:%02X:%02X)\n",
        (sfp->VendorName[0] != '\0') ? sfp->VendorName : "(empty)",
        (unsigned int)sfp->VendorOui[0],
        (unsigned int)sfp->VendorOui[1],
        (unsigned int)sfp->VendorOui[2]);
    printf("  Part Number      : %s (Rev %s)\n",
        (sfp->PartNumber[0] != '\0') ? sfp->PartNumber : "(empty)",
        (sfp->VendorRev[0] != '\0') ? sfp->VendorRev : "-");
    printf("  Serial Number    : %s\n",
        (sfp->SerialNumber[0] != '\0') ? sfp->SerialNumber : "(empty)");
    printf("  Date Code        : %s\n",
        (sfp->DateCode[0] != '\0') ? sfp->DateCode : "(empty)");
    printf("  Checksums        : CC_BASE=%s (0x%02X)  CC_EXT=%s (0x%02X)\n",
        sfp->CcBaseOk ? "OK" : "FAIL", (unsigned int)sfp->CcBaseStored,
        sfp->CcExtOk ? "OK" : "FAIL", (unsigned int)sfp->CcExtStored);

    if (sfp->DdmValid) {
        printf("  DDM Temperature  : ");
        PrintMilliValue((int64_t)sfp->TempMilliC);
        printf(" C\n");

        printf("  DDM Vcc          : ");
        PrintMilliValue((int64_t)(sfp->VccUv / 1000u));
        printf(" V (%u uV)\n", sfp->VccUv);

        if (sfp->DdmHasOpticalPower) {
            printf("  DDM TX Bias      : ");
            PrintMilliValue((int64_t)sfp->TxBiasUa);
            printf(" mA\n");
            PrintSfpOpticalPower("DDM TX Power", sfp->TxPowerTenthUw, sfp->TxPowerMilliDbm);
            PrintSfpOpticalPower("DDM RX Power", sfp->RxPowerTenthUw, sfp->RxPowerMilliDbm);
            printf("  DDM Status/Ctrl  : 0x%02X (TX_FAULT=%u, RX_LOS=%u, TX_DIS=%u)\n",
                (unsigned int)sfp->StatusCtrl,
                (unsigned int)((sfp->StatusCtrl >> 2) & 1u),
                (unsigned int)((sfp->StatusCtrl >> 1) & 1u),
                (unsigned int)((sfp->StatusCtrl >> 7) & 1u));
            printf("  DDM Flags        : Alarms=0x%04X  Warnings=0x%04X\n",
                (unsigned int)sfp->AlarmFlags, (unsigned int)sfp->WarningFlags);
        }
    } else if (sfp->DdmImplemented) {
        if (sfp->DdmAddrChangeReq) {
            printf("  DDM              : Implemented (address-change sequence required; skipped)\n");
        } else if (!sfp->DdmInternalCal && sfp->DdmExternalCal) {
            printf("  DDM              : Implemented (external calibration only)\n");
        } else if (a2ReadAttempted && !a2ReadOk) {
            printf("  DDM              : Implemented (A2h read failed)\n");
        } else {
            printf("  DDM              : Implemented (unavailable)\n");
        }
    } else {
        printf("  DDM              : Not implemented\n");
    }
}

static void ExplainInvalidSfp(int busIndex, uint16_t addr, const uint8_t a0[256]) {
    if (PlatSpiBufferIsAllByte(a0, 256u, 0xFFu)) {
        fprintf(stderr, "I2C [%d] addr=0x%02X: not valid SFP/QSFP EEPROM (all 0xFF).\n",
            busIndex, (unsigned int)addr);
    } else if (PlatSpiBufferIsAllByte(a0, 256u, 0x00u)) {
        fprintf(stderr, "I2C [%d] addr=0x%02X: not valid SFP/QSFP EEPROM (all 0x00).\n",
            busIndex, (unsigned int)addr);
    } else if (PlatSpdLooksValid(a0, 256u)) {
        fprintf(stderr, "I2C [%d] addr=0x%02X: not valid SFP EEPROM (detected DRAM SPD; use 'platctl spd').\n",
            busIndex, (unsigned int)addr);
    } else if (a0[0] == PLAT_SFP_ID_SFP) {
        uint8_t baseCalc = PlatSfpSum8(a0, 63u);
        uint8_t extCalc = PlatSfpSum8(&a0[64], 31u);
        fprintf(stderr,
            "I2C [%d] addr=0x%02X: invalid SFF-8472 EEPROM (extId=0x%02X ccBase=0x%02X/0x%02X ccExt=0x%02X/0x%02X).\n",
            busIndex, (unsigned int)addr,
            (unsigned int)a0[1],
            (unsigned int)a0[63], (unsigned int)baseCalc,
            (unsigned int)a0[95], (unsigned int)extCalc);
    } else if (a0[0] == PLAT_SFP_ID_QSFP ||
               a0[0] == PLAT_SFP_ID_QSFP_PLUS ||
               a0[0] == PLAT_SFP_ID_QSFP28) {
        uint8_t baseCalc = PlatSfpSum8(&a0[128], 63u);
        uint8_t extCalc = PlatSfpSum8(&a0[192], 31u);
        fprintf(stderr,
            "I2C [%d] addr=0x%02X: invalid SFF-8636 EEPROM (id=0x%02X/0x%02X ccBase=0x%02X/0x%02X ccExt=0x%02X/0x%02X).\n",
            busIndex, (unsigned int)addr,
            (unsigned int)a0[0], (unsigned int)a0[128],
            (unsigned int)a0[191], (unsigned int)baseCalc,
            (unsigned int)a0[223], (unsigned int)extCalc);
    } else {
        fprintf(stderr,
            "I2C [%d] addr=0x%02X: not valid SFP/QSFP EEPROM (id=0x%02X).\n",
            busIndex, (unsigned int)addr, (unsigned int)a0[0]);
    }
}

static int CmdSfp(
    int deviceIndex,
    bool hasIndex,
    bool hasAddr,
    uint16_t targetAddr,
    uint32_t speedHz,
    const char *dumpPath
) {
    if (hasAddr && !PlatSfpIsAllowedAddr(targetAddr)) {
        fprintf(stderr,
            "Invalid SFP I2C address 0x%02X: EE1004 write-protect/page range 0x30..0x37 is blocked.\n",
            (unsigned int)targetAddr);
        return 1;
    }

    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int count = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_I2C, paths, PLATCTL_MAX_DEVICES);
    if (count <= 0) {
        fprintf(stderr, "No I2C platform device found (driver not loaded or device missing).\n");
        return 1;
    }

    int startBus = 0;
    int endBus = count - 1;
    if (hasIndex) {
        if (deviceIndex < 0 || deviceIndex >= count) {
            fprintf(stderr, "I2C device index %d out of range (found %d).\n", deviceIndex, count);
            return 1;
        }
        startBus = deviceIndex;
        endBus = deviceIndex;
    }

    uint16_t a0Addr = hasAddr ? targetAddr : (uint16_t)PLAT_SFP_A0_ADDR;
    int matchedCount = 0;
    bool dumpAttempted = false;
    bool hadError = false;

    for (int busIdx = startBus; busIdx <= endBus; busIdx++) {
        HANDLE h = OpenDevicePathW(paths[busIdx], GENERIC_READ | GENERIC_WRITE);
        if (h == INVALID_HANDLE_VALUE) {
            hadError = true;
            continue;
        }

        UINT32 uid = 0u;
        bool hasUid = QueryI2cControllerUid(h, &uid);

        uint8_t raw[512];
        memset(raw, 0, sizeof(raw));

        uint32_t failedOff = 0u;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        if (!I2cReadEeprom256(h, a0Addr, speedHz, raw, &failedOff, &winErr, &xferStatus)) {
            if (winErr == ERROR_ACCESS_DENIED) {
                PrintIoctlError("IOCTL_PLAT_I2C_XFER", winErr);
                hadError = true;
            } else if (hasAddr && hasIndex) {
                fprintf(stderr,
                    "I2C [%d] addr=0x%02X: read failed at offset 0x%02X (winErr=%lu status=0x%08X).\n",
                    busIdx, (unsigned int)a0Addr, failedOff, winErr, (unsigned int)xferStatus);
                hadError = true;
            }
            CloseHandle(h);
            continue;
        }

        if (!PlatSfpLooksValid(raw, 256u)) {
            if (hasAddr && hasIndex) {
                ExplainInvalidSfp(busIdx, a0Addr, raw);
                hadError = true;
            }
            CloseHandle(h);
            continue;
        }

        bool a2Attempted = false;
        bool a2Ok = false;
        size_t totalLen = 256u;
        if (raw[0] == PLAT_SFP_ID_SFP &&
            (raw[92] & 0x40u) != 0u &&
            (raw[92] & 0x04u) == 0u &&
            a0Addr < 0x7Fu &&
            PlatSfpIsAllowedAddr((uint16_t)(a0Addr + 1u))) {
            uint16_t a2Addr = (uint16_t)(a0Addr + 1u);
            a2Attempted = true;
            a2Ok = I2cReadEeprom256(h, a2Addr, speedHz, &raw[256], NULL, NULL, NULL);
            if (a2Ok) {
                totalLen = 512u;
            }
        }

        CloseHandle(h);

        PLAT_SFP_INFO sfp;
        if (!PlatSfpParse(raw, 256u, a2Ok ? &raw[256] : NULL, a2Ok ? 256u : 0u, &sfp)) {
            if (hasAddr) {
                fprintf(stderr, "I2C [%d] addr=0x%02X: failed to parse SFP/QSFP fields.\n",
                    busIdx, (unsigned int)a0Addr);
                hadError = true;
            }
            continue;
        }

        if (matchedCount > 0) {
            printf("\n");
        }
        PrintSfpSummary(busIdx, hasUid, uid, a0Addr, &sfp, a2Attempted, a2Ok);
        matchedCount++;

        if (dumpPath != NULL) {
            if (!dumpAttempted) {
                dumpAttempted = true;
                if (WriteBinaryFile(dumpPath, raw, totalLen)) {
                    printf("  Dumped           : %zu bytes -> '%s'\n", totalLen, dumpPath);
                } else {
                    hadError = true;
                }
            } else {
                fprintf(stderr,
                    "Warning: multiple SFP/QSFP modules matched; only the first was written to '%s' (use -i N to select one).\n",
                    dumpPath);
            }
        }
    }

    if (matchedCount == 0) {
        if (hasAddr && !hasIndex && !hadError) {
            fprintf(stderr,
                "No valid SFP/QSFP transceiver found at addr=0x%02X across %d I2C controller(s).\n",
                (unsigned int)a0Addr, (endBus - startBus) + 1);
            hadError = true;
        } else if (!hasAddr && !hadError) {
            printf("No valid SFP/QSFP transceivers found across %d I2C controller(s).\n",
                (endBus - startBus) + 1);
        }
        if (dumpPath != NULL) {
            fprintf(stderr, "Dump file '%s' was not written (no valid SFP/QSFP found).\n", dumpPath);
            return 1;
        }
        return hadError ? 1 : 0;
    }

    return hadError ? 1 : 0;
}

// ============================================================================
// Subcommand: platctl ec [info] [-i N] [--addr HEX] [--speed HZ]
// ============================================================================
static bool EcQuery(
    HANDLE h,
    uint16_t addr,
    uint32_t speedHz,
    uint8_t type,
    uint8_t cmd,
    const uint8_t *payload,
    uint8_t payloadLen,
    uint8_t expectedDataLen,
    PLAT_EC_RESPONSE *outResp,
    PLAT_EC_STATUS *outEcStatus,
    DWORD *outWinErr,
    INT32 *outXferStatus
) {
    if (outEcStatus != NULL) {
        *outEcStatus = PLAT_EC_BAD_PARAM;
    }
    if (outWinErr != NULL) {
        *outWinErr = ERROR_SUCCESS;
    }
    if (outXferStatus != NULL) {
        *outXferStatus = 0;
    }
    if (outResp == NULL || outEcStatus == NULL || addr > 0x7Fu ||
        expectedDataLen > PLAT_EC_MAX_RX_DATA) {
        return false;
    }

    uint8_t txBuf[PLAT_I2C_MAX_XFER_BYTES];
    size_t txLen = 0u;
    if (!PlatEcBuildRequest(type, cmd, payload, payloadLen, txBuf, sizeof(txBuf), &txLen)) {
        return false;
    }

    uint16_t rxLen = (expectedDataLen == 0u)
        ? 2u
        : (uint16_t)((uint32_t)expectedDataLen + 3u);
    uint8_t rxBuf[PLAT_I2C_MAX_XFER_BYTES];
    memset(rxBuf, 0, sizeof(rxBuf));

    if (!I2cXferRaw(h, addr, speedHz, txBuf, (uint16_t)txLen, rxBuf, rxLen,
                    outWinErr, outXferStatus)) {
        return false;
    }

    *outEcStatus = PlatEcParseResponse(
        (uint8_t)addr, txBuf, txLen, expectedDataLen, rxBuf, rxLen, outResp
    );
    return true;
}

static void PrintEcProbeFailure(
    const char *label,
    bool xferOk,
    PLAT_EC_STATUS ecStatus,
    const PLAT_EC_RESPONSE *resp,
    DWORD winErr,
    INT32 xferStatus
) {
    if (!xferOk) {
        printf("  %-16s : Error (winErr=%lu status=0x%08X)\n",
            label, winErr, (unsigned int)xferStatus);
    } else if (ecStatus == PLAT_EC_OS_LOCKED) {
        printf("  %-16s : OS-locked (errFlag=0x%02X)\n",
            label, (unsigned int)resp->ErrFlag);
    } else if (ecStatus == PLAT_EC_ERR_FLAG) {
        printf("  %-16s : Unavailable (errFlag=0x%02X)\n",
            label, (unsigned int)resp->ErrFlag);
    } else if (ecStatus == PLAT_EC_BAD_PEC) {
        printf("  %-16s : Error (bad PEC read=0x%02X expected=0x%02X)\n",
            label, (unsigned int)resp->PecRead, (unsigned int)resp->PecComputed);
    } else if (ecStatus == PLAT_EC_BAD_LEN) {
        printf("  %-16s : Error (invalid frame length)\n", label);
    } else if (ecStatus == PLAT_EC_OK) {
        printf("  %-16s : Error (empty payload)\n", label);
    } else {
        printf("  %-16s : Error (status=%d)\n", label, (int)ecStatus);
    }
}

static int CmdEc(
    int deviceIndex,
    bool hasIndex,
    bool hasAddr,
    uint16_t targetAddr,
    bool hasSpeed,
    uint32_t speedHz
) {
    uint16_t ecAddr = hasAddr ? targetAddr : (uint16_t)PLAT_EC_DEFAULT_ADDR;
    uint32_t effSpeedHz = (hasSpeed && speedHz > 0u) ? speedHz : (uint32_t)PLAT_EC_DEFAULT_SPEED_HZ;

    if (!PlatEcIsAllowedAddr(ecAddr)) {
        fprintf(stderr,
            "Invalid EC I2C address 0x%02X: must be in 0x08..0x77 excluding EE1004 range 0x30..0x37.\n",
            (unsigned int)ecAddr);
        return 1;
    }

    wchar_t paths[PLATCTL_MAX_DEVICES][PLATCTL_PATH_CHARS];
    int count = EnumerateInterfacePathsW(&GUID_DEVINTERFACE_PLAT_I2C, paths, PLATCTL_MAX_DEVICES);
    if (count <= 0) {
        fprintf(stderr, "No I2C platform device found (driver not loaded or device missing).\n");
        return 1;
    }

    HANDLE matchedHandle = INVALID_HANDLE_VALUE;
    int matchedBus = -1;
    PLAT_EC_RESPONSE verResp;
    memset(&verResp, 0, sizeof(verResp));
    char verStr[16];
    verStr[0] = '\0';

    if (hasIndex) {
        if (deviceIndex < 0 || deviceIndex >= count) {
            fprintf(stderr, "I2C device index %d out of range (found %d).\n", deviceIndex, count);
            return 1;
        }

        HANDLE h = OpenDevicePathW(paths[deviceIndex], GENERIC_READ | GENERIC_WRITE);
        if (h == INVALID_HANDLE_VALUE) {
            return 1;
        }

        PLAT_EC_STATUS verStatus = PLAT_EC_BAD_PARAM;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        bool xferOk = EcQuery(
            h, ecAddr, effSpeedHz,
            PLAT_EC_TYPE_INFO, PLAT_EC_CMD_VERSION, NULL, 0u, 5u,
            &verResp, &verStatus, &winErr, &xferStatus
        );
        if (!xferOk) {
            if (winErr == ERROR_ACCESS_DENIED) {
                PrintIoctlError("IOCTL_PLAT_I2C_XFER", winErr);
            } else {
                fprintf(stderr,
                    "I2C [%d] addr=0x%02X: EC version probe failed (winErr=%lu status=0x%08X).\n",
                    deviceIndex, (unsigned int)ecAddr, winErr, (unsigned int)xferStatus);
            }
            CloseHandle(h);
            return 1;
        }
        if (verStatus != PLAT_EC_OK) {
            if (verStatus == PLAT_EC_BAD_PEC) {
                fprintf(stderr,
                    "I2C [%d] addr=0x%02X: EC version probe failed: bad PEC (read=0x%02X expected=0x%02X).\n",
                    deviceIndex, (unsigned int)ecAddr,
                    (unsigned int)verResp.PecRead, (unsigned int)verResp.PecComputed);
            } else if (verStatus == PLAT_EC_BAD_LEN) {
                fprintf(stderr,
                    "I2C [%d] addr=0x%02X: EC version probe failed: invalid frame length.\n",
                    deviceIndex, (unsigned int)ecAddr);
            } else if (verStatus == PLAT_EC_OS_LOCKED) {
                fprintf(stderr,
                    "I2C [%d] addr=0x%02X: EC version probe failed: OS-locked (errFlag=0x%02X).\n",
                    deviceIndex, (unsigned int)ecAddr, (unsigned int)verResp.ErrFlag);
            } else {
                fprintf(stderr,
                    "I2C [%d] addr=0x%02X: EC version probe failed (status=%d errFlag=0x%02X).\n",
                    deviceIndex, (unsigned int)ecAddr, (int)verStatus, (unsigned int)verResp.ErrFlag);
            }
            CloseHandle(h);
            return 1;
        }
        if (!PlatEcDecodeVersion(verResp.Data, verResp.DataLen, verStr, sizeof(verStr))) {
            fprintf(stderr,
                "I2C [%d] addr=0x%02X: EC version payload is not a valid ASCII version string (len=%u).\n",
                deviceIndex, (unsigned int)ecAddr, (unsigned int)verResp.DataLen);
            CloseHandle(h);
            return 1;
        }

        matchedHandle = h;
        matchedBus = deviceIndex;
    } else {
        bool sawAccessDenied = false;
        for (int busIdx = 0; busIdx < count; busIdx++) {
            DWORD openErr = ERROR_SUCCESS;
            HANDLE h = TryOpenDevicePathW(paths[busIdx], GENERIC_READ | GENERIC_WRITE, &openErr);
            if (h == INVALID_HANDLE_VALUE) {
                if (openErr == ERROR_ACCESS_DENIED) {
                    sawAccessDenied = true;
                }
                continue;
            }

            PLAT_EC_RESPONSE probeResp;
            memset(&probeResp, 0, sizeof(probeResp));
            PLAT_EC_STATUS probeStatus = PLAT_EC_BAD_PARAM;
            DWORD winErr = ERROR_SUCCESS;
            INT32 xferStatus = 0;
            bool xferOk = EcQuery(
                h, ecAddr, effSpeedHz,
                PLAT_EC_TYPE_INFO, PLAT_EC_CMD_VERSION, NULL, 0u, 5u,
                &probeResp, &probeStatus, &winErr, &xferStatus
            );
            if (!xferOk) {
                if (winErr == ERROR_ACCESS_DENIED) {
                    sawAccessDenied = true;
                }
                CloseHandle(h);
                continue;
            }

            if (probeStatus == PLAT_EC_OK &&
                PlatEcDecodeVersion(probeResp.Data, probeResp.DataLen, verStr, sizeof(verStr))) {
                verResp = probeResp;
                matchedHandle = h;
                matchedBus = busIdx;
                break;
            }
            CloseHandle(h);
        }

        if (matchedHandle == INVALID_HANDLE_VALUE) {
            if (sawAccessDenied) {
                fprintf(stderr,
                    "Access denied (err=5): administrator privileges are required for this operation.\n");
            } else {
                fprintf(stderr,
                    "No Huawei W510-compatible EC found at 0x%02X across %d I2C controller(s).\n",
                    (unsigned int)ecAddr, count);
            }
            return 1;
        }
    }

    UINT32 uid = 0u;
    bool hasUid = QueryI2cControllerUid(matchedHandle, &uid);

    if (hasUid) {
        printf("EC I2C [%d] (uid=%u) addr=0x%02X (speed=%u Hz):\n",
            matchedBus, uid, (unsigned int)ecAddr, effSpeedHz);
    } else {
        printf("EC I2C [%d] addr=0x%02X (speed=%u Hz):\n",
            matchedBus, (unsigned int)ecAddr, effSpeedHz);
    }
    printf("  Firmware Version : %s (PEC 0x%02X OK)\n",
        verStr, (unsigned int)verResp.PecRead);

    // 1. MFG Mode (03/BB, payload {0x02}, expectedDataLen=1)
    {
        const uint8_t payload[] = { PLAT_EC_SUB_MFG_GET };
        PLAT_EC_RESPONSE resp;
        memset(&resp, 0, sizeof(resp));
        PLAT_EC_STATUS st = PLAT_EC_BAD_PARAM;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        bool ok = EcQuery(matchedHandle, ecAddr, effSpeedHz,
            PLAT_EC_TYPE_SYS, PLAT_EC_CMD_MFG_MODE, payload, 1u, 1u,
            &resp, &st, &winErr, &xferStatus);
        if (ok && st == PLAT_EC_OK && resp.DataLen >= 1u) {
            if (resp.Data[0] == 0x00u) {
                printf("  MFG Mode         : Normal (0x00)\n");
            } else {
                printf("  MFG Mode         : MFG Active (0x%02X)\n", (unsigned int)resp.Data[0]);
            }
        } else {
            PrintEcProbeFailure("MFG Mode", ok, st, &resp, winErr, xferStatus);
        }
    }

    // 2. AC Recovery (03/BA, payload {0x03}, expectedDataLen=1)
    {
        const uint8_t payload[] = { PLAT_EC_SUB_AC_RECOVERY_GET };
        PLAT_EC_RESPONSE resp;
        memset(&resp, 0, sizeof(resp));
        PLAT_EC_STATUS st = PLAT_EC_BAD_PARAM;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        bool ok = EcQuery(matchedHandle, ecAddr, effSpeedHz,
            PLAT_EC_TYPE_SYS, PLAT_EC_CMD_AC_RECOVERY, payload, 1u, 1u,
            &resp, &st, &winErr, &xferStatus);
        if (ok && st == PLAT_EC_OK && resp.DataLen >= 1u) {
            printf("  AC Recovery      : %s (0x%02X)\n",
                PlatEcAcRecoveryName(resp.Data[0]), (unsigned int)resp.Data[0]);
        } else {
            PrintEcProbeFailure("AC Recovery", ok, st, &resp, winErr, xferStatus);
        }
    }

    // 3. Hang Status (03/BD, payload {0x00}, expectedDataLen=1)
    {
        const uint8_t payload[] = { PLAT_EC_SUB_HANG_STATUS_GET };
        PLAT_EC_RESPONSE resp;
        memset(&resp, 0, sizeof(resp));
        PLAT_EC_STATUS st = PLAT_EC_BAD_PARAM;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        bool ok = EcQuery(matchedHandle, ecAddr, effSpeedHz,
            PLAT_EC_TYPE_SYS, PLAT_EC_CMD_HANG_STATUS, payload, 1u, 1u,
            &resp, &st, &winErr, &xferStatus);
        if (ok && st == PLAT_EC_OK && resp.DataLen >= 1u) {
            if (resp.Data[0] == 0x00u) {
                printf("  Hang Status      : None (0x00)\n");
            } else {
                printf("  Hang Status      : Hang Detected (0x%02X)\n", (unsigned int)resp.Data[0]);
            }
        } else {
            PrintEcProbeFailure("Hang Status", ok, st, &resp, winErr, xferStatus);
        }
    }

    // 4. WDT Timeout Count (03/55, payload {0x04, 0x00, 0x00}, expectedDataLen=1)
    {
        const uint8_t payload[] = { PLAT_EC_SUB_WDT_TIMEOUT_COUNT_GET, 0x00u, 0x00u };
        PLAT_EC_RESPONSE resp;
        memset(&resp, 0, sizeof(resp));
        PLAT_EC_STATUS st = PLAT_EC_BAD_PARAM;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        bool ok = EcQuery(matchedHandle, ecAddr, effSpeedHz,
            PLAT_EC_TYPE_SYS, PLAT_EC_CMD_WDT_TIMEOUT_COUNT, payload, 3u, 1u,
            &resp, &st, &winErr, &xferStatus);
        if (ok && st == PLAT_EC_OK && resp.DataLen >= 1u) {
            printf("  WDT Timeout Cnt  : %u\n", (unsigned int)resp.Data[0]);
        } else {
            PrintEcProbeFailure("WDT Timeout Cnt", ok, st, &resp, winErr, xferStatus);
        }
    }

    // 5. Fan Fault Source (03/C1, payload none, expectedDataLen=1)
    {
        PLAT_EC_RESPONSE resp;
        memset(&resp, 0, sizeof(resp));
        PLAT_EC_STATUS st = PLAT_EC_BAD_PARAM;
        DWORD winErr = ERROR_SUCCESS;
        INT32 xferStatus = 0;
        bool ok = EcQuery(matchedHandle, ecAddr, effSpeedHz,
            PLAT_EC_TYPE_SYS, PLAT_EC_CMD_FAN_FAULT_SOURCE, NULL, 0u, 1u,
            &resp, &st, &winErr, &xferStatus);
        if (ok && st == PLAT_EC_OK && resp.DataLen >= 1u) {
            if (resp.Data[0] == 0x00u) {
                printf("  Fan Fault Source : None (0x00)\n");
            } else {
                printf("  Fan Fault Source : Fault (0x%02X)\n", (unsigned int)resp.Data[0]);
            }
        } else {
            PrintEcProbeFailure("Fan Fault Source", ok, st, &resp, winErr, xferStatus);
        }
    }

    CloseHandle(matchedHandle);
    return 0;
}

static void PrintUsage(void) {
    printf("platctl — Universal Platform CLI (MIT)\n\n");
    printf("Usage: platctl [--index N] <command> [args...]\n\n");
    printf("Commands:\n");
    printf("  info                                     List all discovered RTC / SFC / SCMI / I2C / SPI devices\n");
    printf("  rtc status                               Show hardware RTC driver status & temperature\n");
    printf("  rtc get                                  Read current hardware RTC time\n");
    printf("  rtc set <YYYY-MM-DD> <HH:MM:SS>          Set hardware RTC time (admin)\n");
    printf("  sfc info                                 Show SPI NOR controller, JEDEC ID & SFDP (admin)\n");
    printf("  sfc read <offset> <length> [out.bin]     Read SPI NOR flash (hex dump <=4 KiB or file) (admin)\n");
    printf("  scmi info                                Show SCMI mailbox, protocols & domain counts\n");
    printf("  scmi sensors                             List all SCMI sensors\n");
    printf("  scmi read <sensorId>                     Read an SCMI sensor value\n");
    printf("  scmi raw <protoHex> <msgHex> [txHex...]  Execute raw SCMI command & dump response (admin)\n");
    printf("  i2c info [-i N]                          Show I2C controller information (admin)\n");
    printf("  i2c scan [-i N|--all] [--speed HZ] [--range START-END]\n");
    printf("                                           Scan I2C bus (i2cdetect-style grid, admin)\n");
    printf("  i2c xfer [-i N] <addrHex> <rxLen> [txHex...] [--speed HZ]\n");
    printf("                                           Execute I2C write/read transfer (admin)\n");
    printf("  spi info [-i N]                          Show SPI controller information (admin)\n");
    printf("  spi scan [-i N|--all] [--speed HZ] [--mode 0..3] [--cs START-END]\n");
    printf("                                           Probe SPI chip selects & JEDEC IDs (admin)\n");
    printf("  spi xfer [-i N] <cs> <txHex...> [--speed HZ] [--mode 0..3]\n");
    printf("                                           Execute full-duplex SPI transfer (admin)\n");
    printf("  spd [-i N] [--addr HEX] [--dump FILE] [--speed HZ]\n");
    printf("                                           Scan & decode DDR4 (EE1004) / DDR3 SPD EEPROMs (admin)\n");
    printf("  sfp [-i N] [--addr HEX] [--dump FILE] [--speed HZ]\n");
    printf("                                           Scan & decode SFF-8472 / SFF-8636 SFP/QSFP EEPROMs & DDM (admin)\n");
    printf("  ec [info] [-i N] [--addr HEX] [--speed HZ]\n");
    printf("                                           Read-only Huawei W510-compatible EC status probe (admin)\n");
    printf("\nOptions:\n");
    printf("  --index N, -i N                          Select device index (default: 0, or all buses for spd/sfp/ec)\n");
    printf("  --all                                    Scan all controllers (i2c/spi scan)\n");
    printf("  --speed HZ                               Bus clock speed in Hz (i2c/spi/spd/sfp/ec)\n");
    printf("  --range START-END                        7-bit I2C scan range, e.g. 0x03-0x77 (i2c scan)\n");
    printf("  --addr HEX                               7-bit I2C hex address, e.g. 0x52 or 0x38 (spd/sfp/ec)\n");
    printf("  --dump FILE                              Write raw EEPROM binary to FILE (spd/sfp)\n");
    printf("  --mode 0..3                              SPI mode CPOL/CPHA 0..3 (spi scan/xfer)\n");
    printf("  --cs START-END                           SPI chip-select range, e.g. 0-3 (spi scan)\n");
}

int main(int argc, char **argv) {
    int deviceIndex = 0;
    bool hasIndex = false;
    bool scanAll = false;
    bool hasSpeed = false;
    uint32_t speedHz = 0u;
    const char *rangeStr = NULL;
    bool hasAddr = false;
    uint16_t targetAddr = 0u;
    const char *dumpPath = NULL;
    bool hasMode = false;
    uint8_t spiMode = 0u;
    const char *csRangeStr = NULL;

    char *posArgv[288];
    int posArgc = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--index") == 0 || strcmp(argv[i], "-i") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after %s\n", argv[i]);
                return 1;
            }
            uint32_t idxVal = 0u;
            if (!ParseU32(argv[i + 1], 10, &idxVal) || idxVal >= PLATCTL_MAX_DEVICES) {
                fprintf(stderr, "Invalid device index '%s' (must be 0..%d)\n",
                    argv[i + 1], PLATCTL_MAX_DEVICES - 1);
                return 1;
            }
            deviceIndex = (int)idxVal;
            hasIndex = true;
            i++;
        } else if (strcmp(argv[i], "--all") == 0) {
            scanAll = true;
        } else if (strcmp(argv[i], "--speed") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after --speed\n");
                return 1;
            }
            if (!ParseU32(argv[i + 1], 0, &speedHz)) {
                fprintf(stderr, "Invalid speed '%s'\n", argv[i + 1]);
                return 1;
            }
            hasSpeed = true;
            i++;
        } else if (strcmp(argv[i], "--range") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after --range\n");
                return 1;
            }
            rangeStr = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "--addr") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after --addr\n");
                return 1;
            }
            uint32_t addrVal = 0u;
            if (!ParseU32(argv[i + 1], 16, &addrVal) || addrVal > 0x7Fu) {
                fprintf(stderr, "Invalid 7-bit I2C hex address '%s' (expected 0x00..0x7F)\n",
                    argv[i + 1]);
                return 1;
            }
            targetAddr = (uint16_t)addrVal;
            hasAddr = true;
            i++;
        } else if (strcmp(argv[i], "--dump") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after --dump\n");
                return 1;
            }
            dumpPath = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "--mode") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after --mode\n");
                return 1;
            }
            uint32_t modeVal = 0u;
            if (!ParseU32(argv[i + 1], 10, &modeVal) || modeVal > 3u) {
                fprintf(stderr, "Invalid SPI mode '%s' (must be 0..3)\n", argv[i + 1]);
                return 1;
            }
            spiMode = (uint8_t)modeVal;
            hasMode = true;
            i++;
        } else if (strcmp(argv[i], "--cs") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing value after --cs\n");
                return 1;
            }
            csRangeStr = argv[i + 1];
            i++;
        } else if (posArgc < (int)(sizeof(posArgv) / sizeof(posArgv[0]))) {
            posArgv[posArgc++] = argv[i];
        } else {
            fprintf(stderr, "Too many command-line arguments.\n");
            return 1;
        }
    }

    if (hasIndex && scanAll) {
        fprintf(stderr, "Cannot combine --index/-i with --all.\n");
        return 1;
    }

    if (posArgc == 0) {
        if (scanAll || hasSpeed || rangeStr != NULL || hasAddr || dumpPath != NULL ||
            hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        return CmdPlatformInfo();
    }

    const char *cmd = posArgv[0];
    if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0 || strcmp(cmd, "help") == 0) {
        PrintUsage();
        return 0;
    }

    if (strcmp(cmd, "info") == 0 && posArgc == 1) {
        if (scanAll || hasSpeed || rangeStr != NULL || hasAddr || dumpPath != NULL ||
            hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        return CmdPlatformInfo();
    }

    if (strcmp(cmd, "rtc") == 0 && posArgc >= 2) {
        if (scanAll || hasSpeed || rangeStr != NULL || hasAddr || dumpPath != NULL ||
            hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        if (strcmp(posArgv[1], "status") == 0 && posArgc == 2) {
            return CmdRtcStatus(deviceIndex);
        }
        if (strcmp(posArgv[1], "get") == 0 && posArgc == 2) {
            return CmdRtcGet(deviceIndex);
        }
        if (strcmp(posArgv[1], "set") == 0 && posArgc == 4) {
            return CmdRtcSet(deviceIndex, posArgv[2], posArgv[3]);
        }
        PrintUsage();
        return 1;
    }

    if (strcmp(cmd, "sfc") == 0 && posArgc >= 2) {
        if (scanAll || hasSpeed || rangeStr != NULL || hasAddr || dumpPath != NULL ||
            hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        if (strcmp(posArgv[1], "info") == 0 && posArgc == 2) {
            return CmdSfcInfo(deviceIndex);
        }
        if (strcmp(posArgv[1], "read") == 0 && (posArgc == 4 || posArgc == 5)) {
            const char *outPath = (posArgc == 5) ? posArgv[4] : NULL;
            return CmdSfcRead(deviceIndex, posArgv[2], posArgv[3], outPath);
        }
        PrintUsage();
        return 1;
    }

    if (strcmp(cmd, "scmi") == 0 && posArgc >= 2) {
        if (scanAll || hasSpeed || rangeStr != NULL || hasAddr || dumpPath != NULL ||
            hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        if (strcmp(posArgv[1], "info") == 0 && posArgc == 2) {
            return CmdScmiInfo(deviceIndex);
        }
        if (strcmp(posArgv[1], "sensors") == 0 && posArgc == 2) {
            return CmdScmiSensors(deviceIndex);
        }
        if (strcmp(posArgv[1], "read") == 0 && posArgc == 3) {
            return CmdScmiReadSensor(deviceIndex, posArgv[2]);
        }
        if (strcmp(posArgv[1], "raw") == 0 && posArgc >= 4) {
            return CmdScmiRaw(
                deviceIndex,
                posArgv[2],
                posArgv[3],
                posArgc - 4,
                &posArgv[4]
            );
        }
        PrintUsage();
        return 1;
    }

    if (strcmp(cmd, "i2c") == 0 && posArgc >= 2) {
        if (hasAddr || dumpPath != NULL) {
            PrintUsage();
            return 1;
        }
        if (strcmp(posArgv[1], "info") == 0 && posArgc == 2) {
            if (scanAll || hasSpeed || rangeStr != NULL || hasMode || csRangeStr != NULL) {
                PrintUsage();
                return 1;
            }
            return CmdI2cInfo(deviceIndex);
        }
        if (strcmp(posArgv[1], "scan") == 0 && posArgc == 2) {
            if (hasMode || csRangeStr != NULL) {
                PrintUsage();
                return 1;
            }
            return CmdI2cScan(deviceIndex, scanAll, speedHz, rangeStr);
        }
        if (strcmp(posArgv[1], "xfer") == 0 && posArgc >= 4) {
            if (scanAll || rangeStr != NULL || hasMode || csRangeStr != NULL) {
                PrintUsage();
                return 1;
            }
            return CmdI2cXfer(
                deviceIndex,
                posArgv[2],
                posArgv[3],
                posArgc - 4,
                &posArgv[4],
                speedHz
            );
        }
        PrintUsage();
        return 1;
    }

    if (strcmp(cmd, "spi") == 0 && posArgc >= 2) {
        if (hasAddr || dumpPath != NULL) {
            PrintUsage();
            return 1;
        }
        if (strcmp(posArgv[1], "info") == 0 && posArgc == 2) {
            if (scanAll || hasSpeed || rangeStr != NULL || hasMode || csRangeStr != NULL) {
                PrintUsage();
                return 1;
            }
            return CmdSpiInfo(deviceIndex);
        }
        if (strcmp(posArgv[1], "scan") == 0 && posArgc == 2) {
            if (rangeStr != NULL) {
                PrintUsage();
                return 1;
            }
            return CmdSpiScan(deviceIndex, scanAll, speedHz, spiMode, csRangeStr);
        }
        if (strcmp(posArgv[1], "xfer") == 0 && posArgc >= 4) {
            if (scanAll || rangeStr != NULL || csRangeStr != NULL) {
                PrintUsage();
                return 1;
            }
            return CmdSpiXfer(
                deviceIndex,
                posArgv[2],
                posArgc - 3,
                &posArgv[3],
                speedHz,
                spiMode
            );
        }
        PrintUsage();
        return 1;
    }

    if (strcmp(cmd, "spd") == 0 && posArgc == 1) {
        if (scanAll || rangeStr != NULL || hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        return CmdSpd(deviceIndex, hasIndex, hasAddr, targetAddr, speedHz, dumpPath);
    }

    if (strcmp(cmd, "sfp") == 0 && posArgc == 1) {
        if (scanAll || rangeStr != NULL || hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        return CmdSfp(deviceIndex, hasIndex, hasAddr, targetAddr, speedHz, dumpPath);
    }

    if (strcmp(cmd, "ec") == 0) {
        if (scanAll || rangeStr != NULL || dumpPath != NULL || hasMode || csRangeStr != NULL) {
            PrintUsage();
            return 1;
        }
        if (posArgc == 1 || (posArgc == 2 && strcmp(posArgv[1], "info") == 0)) {
            return CmdEc(deviceIndex, hasIndex, hasAddr, targetAddr, hasSpeed, speedHz);
        }
        if (posArgc >= 2 && strcmp(posArgv[1], "info") != 0) {
            fprintf(stderr, "Unknown ec subcommand '%s'.\n", posArgv[1]);
        } else {
            fprintf(stderr, "Unexpected extra arguments for 'platctl ec'.\n");
        }
        fprintf(stderr, "Usage: platctl ec [info] [-i N] [--addr HEX] [--speed HZ]\n");
        return 1;
    }

    PrintUsage();
    return 1;
}
