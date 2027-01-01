// SPDX-License-Identifier: MIT
#pragma once

// Pure-C parsing, CRC-32, date/time, and fixed-point formatting helpers shared
// between platctl.c and the offline unit test suite.

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat_rtc_ioctl.h"
#include "plat_spi_ioctl.h"

static inline void CopyFixedAscii(
    char *dst,
    size_t dstSize,
    const uint8_t *src,
    size_t srcSize
) {
    if (dst == NULL || dstSize == 0u) {
        return;
    }
    size_t i = 0u;
    if (src != NULL) {
        while (i < srcSize && (i + 1u) < dstSize && src[i] != 0u) {
            unsigned char ch = src[i];
            dst[i] = (ch >= 0x20u && ch <= 0x7Eu) ? (char)ch : '?';
            i++;
        }
    }
    dst[i] = '\0';
}

static inline bool ParseU32(const char *str, int base, uint32_t *outVal) {
    if (str == NULL || str[0] == '\0' || outVal == NULL) {
        return false;
    }
    if (str[0] == '-' || str[0] == '+' || isspace((unsigned char)str[0])) {
        return false;
    }
    errno = 0;
    char *endPtr = NULL;
    unsigned long long val = strtoull(str, &endPtr, base);
    if (errno == ERANGE || endPtr == NULL || endPtr == str ||
        *endPtr != '\0' || val > 0xFFFFFFFFULL) {
        return false;
    }
    *outVal = (uint32_t)val;
    return true;
}

static inline bool ParseHexByte(const char *str, uint8_t *outByte) {
    if (outByte == NULL) {
        return false;
    }
    uint32_t val = 0u;
    if (!ParseU32(str, 16, &val) || val > 0xFFu) {
        return false;
    }
    *outByte = (uint8_t)val;
    return true;
}

static inline uint32_t Crc32Update(uint32_t crc, const uint8_t *data, size_t len) {
    uint32_t c = crc;
    if (data == NULL) {
        return c;
    }
    for (size_t i = 0u; i < len; i++) {
        c ^= (uint32_t)data[i];
        for (int bit = 0; bit < 8; bit++) {
            if ((c & 1u) != 0u) {
                c = (c >> 1) ^ 0xEDB88320u;
            } else {
                c >>= 1;
            }
        }
    }
    return c;
}

static inline const char *WeekdayName(uint8_t wday) {
    static const char *const kDays[7] = {
        "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
    };
    return (wday < 7u) ? kDays[wday] : "???";
}

static inline bool IsLeapYear(uint16_t year) {
    return ((year % 4u) == 0u && (year % 100u) != 0u) || ((year % 400u) == 0u);
}

static inline uint8_t DaysInMonth(uint16_t year, uint8_t month) {
    static const uint8_t kDays[12] = {
        31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u
    };
    if (month < 1u || month > 12u) {
        return 0u;
    }
    if (month == 2u && IsLeapYear(year)) {
        return 29u;
    }
    return kDays[month - 1u];
}

// Sakamoto's algorithm: returns 0=Sunday .. 6=Saturday
static inline uint8_t ComputeWeekday(uint16_t year, uint8_t month, uint8_t day) {
    static const uint8_t kMonthOffsets[12] = {
        0u, 3u, 2u, 5u, 0u, 3u, 5u, 1u, 4u, 6u, 2u, 4u
    };
    uint32_t y = (uint32_t)year;
    if (month < 3u) {
        y -= 1u;
    }
    return (uint8_t)((y + y / 4u - y / 100u + y / 400u + kMonthOffsets[month - 1u] + day) % 7u);
}

static inline bool ParseTwoDigits(const char *p, uint8_t *outVal) {
    if (p == NULL || outVal == NULL ||
        !isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1])) {
        return false;
    }
    *outVal = (uint8_t)((p[0] - '0') * 10 + (p[1] - '0'));
    return true;
}

static inline bool ParseFourDigits(const char *p, uint16_t *outVal) {
    if (p == NULL || outVal == NULL) {
        return false;
    }
    uint32_t acc = 0u;
    for (int i = 0; i < 4; i++) {
        if (!isdigit((unsigned char)p[i])) {
            return false;
        }
        acc = acc * 10u + (uint32_t)(p[i] - '0');
    }
    *outVal = (uint16_t)acc;
    return true;
}

static inline bool ParseDateTimeArgs(
    const char *dateStr,
    const char *timeStr,
    PLAT_RTC_TIME *outTime
) {
    if (dateStr == NULL || timeStr == NULL || outTime == NULL) {
        return false;
    }
    if (strlen(dateStr) != 10u || dateStr[4] != '-' || dateStr[7] != '-') {
        return false;
    }
    if (strlen(timeStr) != 8u || timeStr[2] != ':' || timeStr[5] != ':') {
        return false;
    }

    uint16_t year = 0u;
    uint8_t month = 0u, day = 0u, hour = 0u, minute = 0u, second = 0u;
    if (!ParseFourDigits(&dateStr[0], &year) ||
        !ParseTwoDigits(&dateStr[5], &month) ||
        !ParseTwoDigits(&dateStr[8], &day) ||
        !ParseTwoDigits(&timeStr[0], &hour) ||
        !ParseTwoDigits(&timeStr[3], &minute) ||
        !ParseTwoDigits(&timeStr[6], &second)) {
        return false;
    }

    if (year < 2000u || year > 2099u) {
        return false;
    }
    if (month < 1u || month > 12u) {
        return false;
    }
    uint8_t maxDay = DaysInMonth(year, month);
    if (day < 1u || day > maxDay) {
        return false;
    }
    if (hour > 23u || minute > 59u || second > 59u) {
        return false;
    }

    memset(outTime, 0, sizeof(*outTime));
    outTime->AbiVersion = PLAT_RTC_ABI_VERSION;
    outTime->Size = (UINT32)sizeof(PLAT_RTC_TIME);
    outTime->Year = year;
    outTime->Month = month;
    outTime->Day = day;
    outTime->Weekday = ComputeWeekday(year, month, day);
    outTime->Hour = hour;
    outTime->Minute = minute;
    outTime->Second = second;
    return true;
}

static inline int FormatMilliValue(int64_t milliVal, char *buf, size_t bufSize) {
    if (buf == NULL || bufSize == 0u) {
        return -1;
    }
    if (milliVal < 0) {
        uint64_t absVal = (uint64_t)(-(milliVal + 1)) + 1ULL;
        return snprintf(buf, bufSize, "-%llu.%03llu",
            (unsigned long long)(absVal / 1000ULL),
            (unsigned long long)(absVal % 1000ULL));
    } else {
        uint64_t absVal = (uint64_t)milliVal;
        return snprintf(buf, bufSize, "%llu.%03llu",
            (unsigned long long)(absVal / 1000ULL),
            (unsigned long long)(absVal % 1000ULL));
    }
}

static inline void PrintMilliValue(int64_t milliVal) {
    char buf[32];
    if (FormatMilliValue(milliVal, buf, sizeof(buf)) > 0) {
        fputs(buf, stdout);
    }
}

static inline bool ParseI2cAddrToken(const char *s, size_t len, uint16_t *outAddr) {
    if (s == NULL || len == 0u || len >= 32u || outAddr == NULL) {
        return false;
    }
    char tmp[32];
    memcpy(tmp, s, len);
    tmp[len] = '\0';

    int base = 10;
    if (len >= 2u && tmp[0] == '0' && (tmp[1] == 'x' || tmp[1] == 'X')) {
        if (len == 2u) {
            return false;
        }
        base = 16;
    }

    uint32_t val = 0u;
    if (!ParseU32(tmp, base, &val) || val > 0x7Fu) {
        return false;
    }
    *outAddr = (uint16_t)val;
    return true;
}

static inline bool PlatParseI2cRange(const char *s, uint16_t *outStart, uint16_t *outEnd) {
    if (s == NULL || s[0] == '\0' || outStart == NULL || outEnd == NULL) {
        return false;
    }

    const char *dash = strchr(s, '-');
    uint16_t startVal = 0u;
    uint16_t endVal = 0u;

    if (dash == NULL) {
        if (!ParseI2cAddrToken(s, strlen(s), &startVal)) {
            return false;
        }
        endVal = startVal;
    } else {
        size_t leftLen = (size_t)(dash - s);
        const char *right = dash + 1;
        if (leftLen == 0u || right[0] == '\0' || strchr(right, '-') != NULL) {
            return false;
        }
        if (!ParseI2cAddrToken(s, leftLen, &startVal) ||
            !ParseI2cAddrToken(right, strlen(right), &endVal)) {
            return false;
        }
        if (startVal > endVal) {
            return false;
        }
    }

    *outStart = startVal;
    *outEnd = endVal;
    return true;
}

static inline bool PlatI2cBitmapGet(const uint8_t bitmap[16], uint8_t addr) {
    if (bitmap == NULL || addr >= 128u) {
        return false;
    }
    return ((bitmap[addr >> 3] & (uint8_t)(1u << (addr & 7u))) != 0u);
}

static inline void PlatI2cBitmapSet(uint8_t bitmap[16], uint8_t addr) {
    if (bitmap == NULL || addr >= 128u) {
        return;
    }
    bitmap[addr >> 3] |= (uint8_t)(1u << (addr & 7u));
}

static inline const char *PlatSpiJedecVendorName(uint8_t mfrId) {
    switch (mfrId) {
    case 0x01u: return "Infineon/Spansion";
    case 0x0Bu: return "XTX";
    case 0x1Cu: return "EON";
    case 0x1Fu: return "Renesas/Atmel";
    case 0x20u: return "Micron/ST";
    case 0x5Eu: return "Zbit";
    case 0x68u: return "Boya";
    case 0x85u: return "Puya";
    case 0x9Du: return "ISSI";
    case 0xA1u: return "Fudan Micro";
    case 0xBFu: return "Microchip/SST";
    case 0xC2u: return "Macronix";
    case 0xC8u: return "GigaDevice";
    case 0xEFu: return "Winbond";
    default:    return "Unknown";
    }
}

static inline bool PlatSpiBufferIsAllByte(const uint8_t *buf, size_t len, uint8_t val) {
    if (buf == NULL || len == 0u) {
        return false;
    }
    for (size_t i = 0u; i < len; i++) {
        if (buf[i] != val) {
            return false;
        }
    }
    return true;
}

static inline bool PlatParseCsRange(const char *s, uint32_t *outStart, uint32_t *outEnd) {
    if (s == NULL || s[0] == '\0' || outStart == NULL || outEnd == NULL) {
        return false;
    }
    const char *dash = strchr(s, '-');
    uint32_t startCs = 0u;
    uint32_t endCs = 0u;

    if (dash == NULL) {
        if (!ParseU32(s, 10, &startCs) || startCs >= PLAT_SPI_MAX_SCAN_CS) {
            return false;
        }
        endCs = startCs;
    } else {
        size_t leftLen = (size_t)(dash - s);
        const char *right = dash + 1;
        if (leftLen == 0u || leftLen >= 32u || right[0] == '\0' || strchr(right, '-') != NULL) {
            return false;
        }
        char leftBuf[32];
        memcpy(leftBuf, s, leftLen);
        leftBuf[leftLen] = '\0';
        if (!ParseU32(leftBuf, 10, &startCs) ||
            !ParseU32(right, 10, &endCs) ||
            startCs > endCs ||
            endCs >= PLAT_SPI_MAX_SCAN_CS) {
            return false;
        }
    }

    *outStart = startCs;
    *outEnd = endCs;
    return true;
}
