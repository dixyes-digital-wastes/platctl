// SPDX-License-Identifier: MIT
//
// Offline pure-C unit tests for platctl MIT IOCTL ABI headers and platctl_parse.h

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#endif

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Include all 5 shared IOCTL headers together in one strict C11 translation unit
// to verify PLAT_IOCTL_TYPES_DEFINED prevents duplicate typedefs.
#include "plat_rtc_ioctl.h"
#include "plat_sfc_ioctl.h"
#include "plat_scmi_ioctl.h"
#include "plat_i2c_ioctl.h"
#include "plat_spi_ioctl.h"
#include "platctl_parse.h"
#include "platctl_spd.h"
#include "platctl_sfp.h"
#include "platctl_ec.h"

// Compile-time ABI flag & layout assertions
_Static_assert(PLAT_RTC_FLAG_VALID == (1u << 0), "PLAT_RTC_FLAG_VALID value");
_Static_assert(PLAT_RTC_FLAG_POWER_LOST == (1u << 1), "PLAT_RTC_FLAG_POWER_LOST value");
_Static_assert(PLAT_SCMI_FLAG_SHMEM_MAPPED == (1u << 0), "PLAT_SCMI_FLAG_SHMEM_MAPPED value");
_Static_assert(PLAT_SCMI_FLAG_FW_ONLINE == (1u << 1), "PLAT_SCMI_FLAG_FW_ONLINE value");

_Static_assert(sizeof(PLAT_RTC_STATUS) == 104u, "PLAT_RTC_STATUS size mismatch");
_Static_assert(offsetof(PLAT_RTC_STATUS, DriverName) == 8u, "PLAT_RTC_STATUS.DriverName offset");
_Static_assert(offsetof(PLAT_RTC_STATUS, ChipName) == 40u, "PLAT_RTC_STATUS.ChipName offset");
_Static_assert(offsetof(PLAT_RTC_STATUS, Flags) == 72u, "PLAT_RTC_STATUS.Flags offset");
_Static_assert(offsetof(PLAT_RTC_STATUS, BusAddress) == 76u, "PLAT_RTC_STATUS.BusAddress offset");
_Static_assert(offsetof(PLAT_RTC_STATUS, RawDiag) == 80u, "PLAT_RTC_STATUS.RawDiag offset");
_Static_assert(offsetof(PLAT_RTC_STATUS, TempMilliC) == 84u, "PLAT_RTC_STATUS.TempMilliC offset");
_Static_assert(offsetof(PLAT_RTC_STATUS, LastSyncNtStatus) == 100u, "PLAT_RTC_STATUS.LastSyncNtStatus offset");

_Static_assert(sizeof(PLAT_RTC_TIME) == 32u, "PLAT_RTC_TIME size mismatch");
_Static_assert(offsetof(PLAT_RTC_TIME, Year) == 8u, "PLAT_RTC_TIME.Year offset");
_Static_assert(offsetof(PLAT_RTC_TIME, Flags) == 16u, "PLAT_RTC_TIME.Flags offset");
_Static_assert(offsetof(PLAT_RTC_TIME, TempMilliC) == 20u, "PLAT_RTC_TIME.TempMilliC offset");
_Static_assert(offsetof(PLAT_RTC_TIME, SystemTime100ns) == 24u, "PLAT_RTC_TIME.SystemTime100ns offset");

_Static_assert(sizeof(PLAT_SFC_INFO) == 184u, "PLAT_SFC_INFO size mismatch");
_Static_assert(offsetof(PLAT_SFC_INFO, ControllerVersion) == 72u, "PLAT_SFC_INFO.ControllerVersion offset");
_Static_assert(offsetof(PLAT_SFC_INFO, JedecId) == 104u, "PLAT_SFC_INFO.JedecId offset");
_Static_assert(offsetof(PLAT_SFC_INFO, ReadOpcode) == 111u, "PLAT_SFC_INFO.ReadOpcode offset");
_Static_assert(offsetof(PLAT_SFC_INFO, ReadDummyCycles) == 112u, "PLAT_SFC_INFO.ReadDummyCycles offset");
_Static_assert(offsetof(PLAT_SFC_INFO, AddrWidthBytes) == 113u, "PLAT_SFC_INFO.AddrWidthBytes offset");
_Static_assert(offsetof(PLAT_SFC_INFO, SfdpBfpDwords) == 116u, "PLAT_SFC_INFO.SfdpBfpDwords offset");
_Static_assert(offsetof(PLAT_SFC_INFO, SfdpBfp) == 120u, "PLAT_SFC_INFO.SfdpBfp offset");

_Static_assert(sizeof(PLAT_SFC_READ_REQ) == 16u, "PLAT_SFC_READ_REQ size mismatch");

_Static_assert(sizeof(PLAT_SCMI_INFO) == 192u, "PLAT_SCMI_INFO size mismatch");
_Static_assert(offsetof(PLAT_SCMI_INFO, DoorbellPhysBase) == 72u, "PLAT_SCMI_INFO.DoorbellPhysBase offset");
_Static_assert(offsetof(PLAT_SCMI_INFO, ShmemPhysBase) == 80u, "PLAT_SCMI_INFO.ShmemPhysBase offset");
_Static_assert(offsetof(PLAT_SCMI_INFO, Flags) == 92u, "PLAT_SCMI_INFO.Flags offset");
_Static_assert(offsetof(PLAT_SCMI_INFO, VendorId) == 112u, "PLAT_SCMI_INFO.VendorId offset");
_Static_assert(offsetof(PLAT_SCMI_INFO, Protocols) == 144u, "PLAT_SCMI_INFO.Protocols offset");
_Static_assert(offsetof(PLAT_SCMI_INFO, SensorCount) == 176u, "PLAT_SCMI_INFO.SensorCount offset");
_Static_assert(offsetof(PLAT_SCMI_INFO, PowerDomainCount) == 188u, "PLAT_SCMI_INFO.PowerDomainCount offset");

_Static_assert(sizeof(PLAT_SCMI_SENSOR_REQ) == 4u, "PLAT_SCMI_SENSOR_REQ size mismatch");
_Static_assert(sizeof(PLAT_SCMI_SENSOR_DESC) == 36u, "PLAT_SCMI_SENSOR_DESC size mismatch");
_Static_assert(offsetof(PLAT_SCMI_SENSOR_DESC, Name) == 20u, "PLAT_SCMI_SENSOR_DESC.Name offset");
_Static_assert(sizeof(PLAT_SCMI_SENSOR_READING) == 48u, "PLAT_SCMI_SENSOR_READING size mismatch");
_Static_assert(offsetof(PLAT_SCMI_SENSOR_READING, RawValue) == 16u, "PLAT_SCMI_SENSOR_READING.RawValue offset");
_Static_assert(offsetof(PLAT_SCMI_SENSOR_READING, ScaledMilliValue) == 24u, "PLAT_SCMI_SENSOR_READING.ScaledMilliValue offset");
_Static_assert(offsetof(PLAT_SCMI_SENSOR_READING, Timestamp) == 40u, "PLAT_SCMI_SENSOR_READING.Timestamp offset");
_Static_assert(sizeof(PLAT_SCMI_RAW_XFER) == 108u, "PLAT_SCMI_RAW_XFER size mismatch");
_Static_assert(offsetof(PLAT_SCMI_RAW_XFER, ScmiStatus) == 8u, "PLAT_SCMI_RAW_XFER.ScmiStatus offset");
_Static_assert(offsetof(PLAT_SCMI_RAW_XFER, Payload) == 12u, "PLAT_SCMI_RAW_XFER.Payload offset");

// I2C ABI compile-time assertions
_Static_assert(PLAT_I2C_ABI_VERSION == 1u, "PLAT_I2C_ABI_VERSION");
_Static_assert(FILE_DEVICE_PLAT_I2C == 0x8033u, "FILE_DEVICE_PLAT_I2C");
_Static_assert(PLAT_I2C_ID_STR_MAX == 32u, "PLAT_I2C_ID_STR_MAX");
_Static_assert(PLAT_I2C_MAX_XFER_BYTES == 64u, "PLAT_I2C_MAX_XFER_BYTES");
_Static_assert(PLAT_I2C_FLAG_READY == (1u << 0), "PLAT_I2C_FLAG_READY");
_Static_assert(PLAT_I2C_FLAG_HAS_10BIT == (1u << 1), "PLAT_I2C_FLAG_HAS_10BIT");
_Static_assert(PLAT_I2C_FLAG_HAS_FAST_MODE == (1u << 2), "PLAT_I2C_FLAG_HAS_FAST_MODE");
_Static_assert(PLAT_I2C_FLAG_HAS_DSD_TIMING == (1u << 3), "PLAT_I2C_FLAG_HAS_DSD_TIMING");
_Static_assert(PLAT_I2C_PROBE_READ_1B == 0u, "PLAT_I2C_PROBE_READ_1B");
_Static_assert(PLAT_I2C_PROBE_WRITE_0B == 1u, "PLAT_I2C_PROBE_WRITE_0B");
_Static_assert(PLAT_I2C_ADDR_NONE == 0u, "PLAT_I2C_ADDR_NONE");
_Static_assert(PLAT_I2C_ADDR_PRESENT == 1u, "PLAT_I2C_ADDR_PRESENT");
_Static_assert(PLAT_I2C_ADDR_BUS_ERROR == 2u, "PLAT_I2C_ADDR_BUS_ERROR");
_Static_assert(PLAT_I2C_ADDR_SKIPPED == 3u, "PLAT_I2C_ADDR_SKIPPED");
_Static_assert(PLAT_I2C_XFER_FLAG_10BIT == (1u << 0), "PLAT_I2C_XFER_FLAG_10BIT");

_Static_assert(sizeof(PLAT_I2C_INFO) == 104u, "PLAT_I2C_INFO size mismatch");
_Static_assert(offsetof(PLAT_I2C_INFO, DriverName) == 8u, "PLAT_I2C_INFO.DriverName offset");
_Static_assert(offsetof(PLAT_I2C_INFO, ChipName) == 40u, "PLAT_I2C_INFO.ChipName offset");
_Static_assert(offsetof(PLAT_I2C_INFO, ControllerUid) == 72u, "PLAT_I2C_INFO.ControllerUid offset");
_Static_assert(offsetof(PLAT_I2C_INFO, Flags) == 84u, "PLAT_I2C_INFO.Flags offset");
_Static_assert(offsetof(PLAT_I2C_INFO, Reserved) == 100u, "PLAT_I2C_INFO.Reserved offset");

_Static_assert(sizeof(PLAT_I2C_SCAN_REQ) == 24u, "PLAT_I2C_SCAN_REQ size mismatch");
_Static_assert(offsetof(PLAT_I2C_SCAN_REQ, StartAddr) == 8u, "PLAT_I2C_SCAN_REQ.StartAddr offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_REQ, EndAddr) == 10u, "PLAT_I2C_SCAN_REQ.EndAddr offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_REQ, SpeedHz) == 12u, "PLAT_I2C_SCAN_REQ.SpeedHz offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_REQ, Flags) == 20u, "PLAT_I2C_SCAN_REQ.Flags offset");

_Static_assert(sizeof(PLAT_I2C_SCAN_RESULT) == 300u, "PLAT_I2C_SCAN_RESULT size mismatch");
_Static_assert(offsetof(PLAT_I2C_SCAN_RESULT, FoundCount) == 20u, "PLAT_I2C_SCAN_RESULT.FoundCount offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_RESULT, ErrorCount) == 24u, "PLAT_I2C_SCAN_RESULT.ErrorCount offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_RESULT, PresentBitmap) == 28u, "PLAT_I2C_SCAN_RESULT.PresentBitmap offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_RESULT, SampleByte) == 44u, "PLAT_I2C_SCAN_RESULT.SampleByte offset");
_Static_assert(offsetof(PLAT_I2C_SCAN_RESULT, StatusPerAddr) == 172u, "PLAT_I2C_SCAN_RESULT.StatusPerAddr offset");

_Static_assert(sizeof(PLAT_I2C_XFER) == 152u, "PLAT_I2C_XFER size mismatch");
_Static_assert(offsetof(PLAT_I2C_XFER, Address) == 8u, "PLAT_I2C_XFER.Address offset");
_Static_assert(offsetof(PLAT_I2C_XFER, Flags) == 14u, "PLAT_I2C_XFER.Flags offset");
_Static_assert(offsetof(PLAT_I2C_XFER, TransferStatus) == 20u, "PLAT_I2C_XFER.TransferStatus offset");
_Static_assert(offsetof(PLAT_I2C_XFER, TxData) == 24u, "PLAT_I2C_XFER.TxData offset");
_Static_assert(offsetof(PLAT_I2C_XFER, RxData) == 88u, "PLAT_I2C_XFER.RxData offset");

// SPI ABI compile-time assertions
_Static_assert(PLAT_SPI_ABI_VERSION == 1u, "PLAT_SPI_ABI_VERSION");
_Static_assert(FILE_DEVICE_PLAT_SPI == 0x8034u, "FILE_DEVICE_PLAT_SPI");
_Static_assert(PLAT_SPI_ID_STR_MAX == 32u, "PLAT_SPI_ID_STR_MAX");
_Static_assert(PLAT_SPI_MAX_SCAN_CS == 8u, "PLAT_SPI_MAX_SCAN_CS");
_Static_assert(PLAT_SPI_MAX_XFER_BYTES == 256u, "PLAT_SPI_MAX_XFER_BYTES");
_Static_assert(PLAT_SPI_MAX_CUSTOM_PROBE == 16u, "PLAT_SPI_MAX_CUSTOM_PROBE");
_Static_assert(PLAT_SPI_JEDEC_LEN == 6u, "PLAT_SPI_JEDEC_LEN");
_Static_assert(PLAT_SPI_FLAG_READY == (1u << 0), "PLAT_SPI_FLAG_READY");
_Static_assert(PLAT_SPI_FLAG_HAS_GPIO_CS == (1u << 1), "PLAT_SPI_FLAG_HAS_GPIO_CS");
_Static_assert(PLAT_SPI_FLAG_HAS_NATIVE_CS == (1u << 2), "PLAT_SPI_FLAG_HAS_NATIVE_CS");
_Static_assert(PLAT_SPI_FLAG_FULL_DUPLEX == (1u << 3), "PLAT_SPI_FLAG_FULL_DUPLEX");
_Static_assert(PLAT_SPI_CS_FLAG_VALID == (1u << 0), "PLAT_SPI_CS_FLAG_VALID");
_Static_assert(PLAT_SPI_CS_FLAG_GPIO_CS == (1u << 1), "PLAT_SPI_CS_FLAG_GPIO_CS");
_Static_assert(PLAT_SPI_CS_FLAG_MISO_ACTIVE == (1u << 2), "PLAT_SPI_CS_FLAG_MISO_ACTIVE");
_Static_assert(PLAT_SPI_CS_FLAG_JEDEC_VALID == (1u << 3), "PLAT_SPI_CS_FLAG_JEDEC_VALID");
_Static_assert(PLAT_SPI_CS_FLAG_MISO_ALL_FF == (1u << 4), "PLAT_SPI_CS_FLAG_MISO_ALL_FF");
_Static_assert(PLAT_SPI_CS_FLAG_MISO_ALL_00 == (1u << 5), "PLAT_SPI_CS_FLAG_MISO_ALL_00");

_Static_assert(sizeof(PLAT_SPI_INFO) == 108u, "PLAT_SPI_INFO size mismatch");
_Static_assert(offsetof(PLAT_SPI_INFO, DriverName) == 8u, "PLAT_SPI_INFO.DriverName offset");
_Static_assert(offsetof(PLAT_SPI_INFO, ChipName) == 40u, "PLAT_SPI_INFO.ChipName offset");
_Static_assert(offsetof(PLAT_SPI_INFO, ControllerUid) == 72u, "PLAT_SPI_INFO.ControllerUid offset");
_Static_assert(offsetof(PLAT_SPI_INFO, NumCs) == 92u, "PLAT_SPI_INFO.NumCs offset");
_Static_assert(offsetof(PLAT_SPI_INFO, Flags) == 104u, "PLAT_SPI_INFO.Flags offset");

_Static_assert(sizeof(PLAT_SPI_SCAN_REQ) == 40u, "PLAT_SPI_SCAN_REQ size mismatch");
_Static_assert(offsetof(PLAT_SPI_SCAN_REQ, StartCs) == 8u, "PLAT_SPI_SCAN_REQ.StartCs offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_REQ, SpiMode) == 20u, "PLAT_SPI_SCAN_REQ.SpiMode offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_REQ, CustomTx) == 24u, "PLAT_SPI_SCAN_REQ.CustomTx offset");

_Static_assert(sizeof(PLAT_SPI_SCAN_ENTRY) == 48u, "PLAT_SPI_SCAN_ENTRY size mismatch");
_Static_assert(offsetof(PLAT_SPI_SCAN_ENTRY, Flags) == 12u, "PLAT_SPI_SCAN_ENTRY.Flags offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_ENTRY, ProbeStatus) == 16u, "PLAT_SPI_SCAN_ENTRY.ProbeStatus offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_ENTRY, JedecId) == 20u, "PLAT_SPI_SCAN_ENTRY.JedecId offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_ENTRY, StatusRx) == 26u, "PLAT_SPI_SCAN_ENTRY.StatusRx offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_ENTRY, CustomRx) == 30u, "PLAT_SPI_SCAN_ENTRY.CustomRx offset");
_Static_assert(offsetof(PLAT_SPI_SCAN_ENTRY, Pad) == 46u, "PLAT_SPI_SCAN_ENTRY.Pad offset");

_Static_assert(sizeof(PLAT_SPI_SCAN_RESULT) == 400u, "PLAT_SPI_SCAN_RESULT size mismatch");
_Static_assert(offsetof(PLAT_SPI_SCAN_RESULT, Entries) == 16u, "PLAT_SPI_SCAN_RESULT.Entries offset");

_Static_assert(sizeof(PLAT_SPI_XFER) == 540u, "PLAT_SPI_XFER size mismatch");
_Static_assert(offsetof(PLAT_SPI_XFER, ChipSelect) == 8u, "PLAT_SPI_XFER.ChipSelect offset");
_Static_assert(offsetof(PLAT_SPI_XFER, SpiMode) == 16u, "PLAT_SPI_XFER.SpiMode offset");
_Static_assert(offsetof(PLAT_SPI_XFER, Length) == 18u, "PLAT_SPI_XFER.Length offset");
_Static_assert(offsetof(PLAT_SPI_XFER, TransferStatus) == 24u, "PLAT_SPI_XFER.TransferStatus offset");
_Static_assert(offsetof(PLAT_SPI_XFER, TxData) == 28u, "PLAT_SPI_XFER.TxData offset");
_Static_assert(offsetof(PLAT_SPI_XFER, RxData) == 284u, "PLAT_SPI_XFER.RxData offset");

static int g_testsRun = 0;
static int g_testsFailed = 0;

static bool CheckExpr(bool ok, const char *file, int line, const char *expr) {
    if (!ok) {
        fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
        g_testsFailed++;
        return false;
    }
    return true;
}

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!CheckExpr((expr), __FILE__, __LINE__, #expr)) {                   \
            return;                                                            \
        }                                                                      \
    } while (0)

#define RUN_TEST(fn)                                                           \
    do {                                                                       \
        int beforeFail = g_testsFailed;                                        \
        g_testsRun++;                                                          \
        fn();                                                                  \
        if (g_testsFailed == beforeFail) {                                     \
            printf("  [PASS] %s\n", #fn);                                      \
        } else {                                                               \
            printf("  [FAIL] %s\n", #fn);                                      \
        }                                                                      \
    } while (0)

static void TestAbiConstantsAndLayout(void) {
    CHECK(PLAT_RTC_FLAG_VALID == (1u << 0));
    CHECK(PLAT_RTC_FLAG_POWER_LOST == (1u << 1));
    CHECK(PLAT_SCMI_FLAG_SHMEM_MAPPED == (1u << 0));
    CHECK(PLAT_SCMI_FLAG_FW_ONLINE == (1u << 1));

    PLAT_RTC_STATUS st;
    memset(&st, 0, sizeof(st));
    CHECK(sizeof(st.RawDiag) == 4u);
    CHECK(sizeof(st) == 104u);

    PLAT_SFC_INFO sfc;
    memset(&sfc, 0, sizeof(sfc));
    sfc.ReadDummyCycles = 8u;
    CHECK(sfc.ReadDummyCycles == 8u);
    CHECK(sizeof(sfc) == 184u);

    PLAT_SCMI_INFO scmi;
    memset(&scmi, 0, sizeof(scmi));
    scmi.Flags = PLAT_SCMI_FLAG_SHMEM_MAPPED | PLAT_SCMI_FLAG_FW_ONLINE;
    CHECK((scmi.Flags & PLAT_SCMI_FLAG_FW_ONLINE) != 0u);
    CHECK(sizeof(scmi) == 192u);
}

static void TestParseDateTimeArgsValid(void) {
    PLAT_RTC_TIME tm;

    // 2026-01-01 is Thursday (4)
    CHECK(ParseDateTimeArgs("2026-01-01", "00:00:00", &tm));
    CHECK(tm.AbiVersion == PLAT_RTC_ABI_VERSION);
    CHECK(tm.Size == (UINT32)sizeof(PLAT_RTC_TIME));
    CHECK(tm.Year == 2026u);
    CHECK(tm.Month == 1u);
    CHECK(tm.Day == 1u);
    CHECK(tm.Weekday == 4u);
    CHECK(tm.Hour == 0u);
    CHECK(tm.Minute == 0u);
    CHECK(tm.Second == 0u);

    // Lower bound: 2000-01-01 is Saturday (6)
    CHECK(ParseDateTimeArgs("2000-01-01", "00:00:00", &tm));
    CHECK(tm.Year == 2000u && tm.Month == 1u && tm.Day == 1u && tm.Weekday == 6u);

    // Upper bound: 2099-12-31 is Thursday (4)
    CHECK(ParseDateTimeArgs("2099-12-31", "23:59:59", &tm));
    CHECK(tm.Year == 2099u && tm.Month == 12u && tm.Day == 31u && tm.Weekday == 4u);
    CHECK(tm.Hour == 23u && tm.Minute == 59u && tm.Second == 59u);

    // Leap year Feb 29: 2024 (Thursday=4), 2028 (Tuesday=2), 2000 (Tuesday=2)
    CHECK(ParseDateTimeArgs("2024-02-29", "12:34:56", &tm));
    CHECK(tm.Year == 2024u && tm.Month == 2u && tm.Day == 29u && tm.Weekday == 4u);
    CHECK(tm.Hour == 12u && tm.Minute == 34u && tm.Second == 56u);

    CHECK(ParseDateTimeArgs("2028-02-29", "23:59:59", &tm));
    CHECK(tm.Year == 2028u && tm.Month == 2u && tm.Day == 29u && tm.Weekday == 2u);

    CHECK(ParseDateTimeArgs("2000-02-29", "06:07:08", &tm));
    CHECK(tm.Year == 2000u && tm.Month == 2u && tm.Day == 29u && tm.Weekday == 2u);

    // 30-day and 31-day month boundaries
    CHECK(ParseDateTimeArgs("2026-04-30", "10:20:30", &tm));
    CHECK(ParseDateTimeArgs("2026-01-31", "10:20:30", &tm));
}

static void TestParseDateTimeArgsInvalid(void) {
    PLAT_RTC_TIME tm;

    // Non-leap year Feb 29 rejected
    CHECK(!ParseDateTimeArgs("2027-02-29", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-02-29", "12:00:00", &tm));

    // Out-of-range days
    CHECK(!ParseDateTimeArgs("2024-02-30", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-04-31", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-00", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-32", "12:00:00", &tm));

    // Out-of-range months
    CHECK(!ParseDateTimeArgs("2026-00-15", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-13-15", "12:00:00", &tm));

    // Out-of-range years (< 2000 or > 2099)
    CHECK(!ParseDateTimeArgs("1999-12-31", "23:59:59", &tm));
    CHECK(!ParseDateTimeArgs("2100-01-01", "00:00:00", &tm));

    // Out-of-range time components
    CHECK(!ParseDateTimeArgs("2026-01-01", "24:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", "12:60:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", "12:00:60", &tm));

    // Malformed strings and NULLs
    CHECK(!ParseDateTimeArgs("2026/01/01", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-1-01", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-011", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", "12-00-00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", "12:00", &tm));
    CHECK(!ParseDateTimeArgs("202a-01-01", "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", "12:00:0x", &tm));
    CHECK(!ParseDateTimeArgs(NULL, "12:00:00", &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", NULL, &tm));
    CHECK(!ParseDateTimeArgs("2026-01-01", "12:00:00", NULL));
}

static void TestParseU32(void) {
    uint32_t v = 0xDEADBEEFu;

    // Decimal
    CHECK(ParseU32("0", 10, &v) && v == 0u);
    CHECK(ParseU32("42", 10, &v) && v == 42u);
    CHECK(ParseU32("4294967295", 10, &v) && v == 0xFFFFFFFFu);

    // Auto-base (decimal and 0x hex)
    CHECK(ParseU32("0", 0, &v) && v == 0u);
    CHECK(ParseU32("256", 0, &v) && v == 256u);
    CHECK(ParseU32("0x0", 0, &v) && v == 0u);
    CHECK(ParseU32("0x10", 0, &v) && v == 16u);
    CHECK(ParseU32("0X10000", 0, &v) && v == 0x10000u);
    CHECK(ParseU32("0xFFFFFFFF", 0, &v) && v == 0xFFFFFFFFu);
    CHECK(ParseU32("0xdeadBEEF", 0, &v) && v == 0xDEADBEEFu);

    // Overflow (> UINT32_MAX)
    CHECK(!ParseU32("4294967296", 10, &v));
    CHECK(!ParseU32("0x100000000", 0, &v));
    CHECK(!ParseU32("99999999999999999999999999999", 10, &v));

    // Trailing junk / wrong base / signs / whitespace / empty / NULL
    CHECK(!ParseU32("123abc", 10, &v));
    CHECK(!ParseU32("0x10g", 0, &v));
    CHECK(!ParseU32("0x", 0, &v));
    CHECK(!ParseU32("0x10", 10, &v));
    CHECK(!ParseU32("12 ", 10, &v));
    CHECK(!ParseU32(" 12", 10, &v));
    CHECK(!ParseU32("-1", 10, &v));
    CHECK(!ParseU32("+1", 10, &v));
    CHECK(!ParseU32("", 10, &v));
    CHECK(!ParseU32(NULL, 10, &v));
    CHECK(!ParseU32("12", 10, NULL));
}

static void TestParseHexByte(void) {
    uint8_t b = 0u;

    CHECK(ParseHexByte("0", &b) && b == 0x00u);
    CHECK(ParseHexByte("00", &b) && b == 0x00u);
    CHECK(ParseHexByte("a", &b) && b == 0x0Au);
    CHECK(ParseHexByte("10", &b) && b == 0x10u);
    CHECK(ParseHexByte("ff", &b) && b == 0xFFu);
    CHECK(ParseHexByte("FF", &b) && b == 0xFFu);
    CHECK(ParseHexByte("0x00", &b) && b == 0x00u);
    CHECK(ParseHexByte("0x15", &b) && b == 0x15u);
    CHECK(ParseHexByte("0XAb", &b) && b == 0xABu);
    CHECK(ParseHexByte("0xFF", &b) && b == 0xFFu);

    // Out of range (> 0xFF) and invalid inputs
    CHECK(!ParseHexByte("100", &b));
    CHECK(!ParseHexByte("0x100", &b));
    CHECK(!ParseHexByte("FFFF", &b));
    CHECK(!ParseHexByte("0x", &b));
    CHECK(!ParseHexByte("gg", &b));
    CHECK(!ParseHexByte("1z", &b));
    CHECK(!ParseHexByte("-1", &b));
    CHECK(!ParseHexByte("+1", &b));
    CHECK(!ParseHexByte(" 01", &b));
    CHECK(!ParseHexByte("", &b));
    CHECK(!ParseHexByte(NULL, &b));
    CHECK(!ParseHexByte("10", NULL));
}

static void TestCrc32Update(void) {
    static const uint8_t kStdVec[] = "123456789";

    // Standard IEEE 802.3 CRC-32 check value: "123456789" -> 0xCBF43926
    uint32_t crc = Crc32Update(0xFFFFFFFFu, kStdVec, 9u) ^ 0xFFFFFFFFu;
    CHECK(crc == 0xCBF43926u);

    // Empty input
    uint32_t emptyCrc = Crc32Update(0xFFFFFFFFu, kStdVec, 0u) ^ 0xFFFFFFFFu;
    CHECK(emptyCrc == 0x00000000u);

    // Single-byte chunked update
    uint32_t byteWise = 0xFFFFFFFFu;
    for (size_t i = 0u; i < 9u; i++) {
        byteWise = Crc32Update(byteWise, &kStdVec[i], 1u);
    }
    CHECK((byteWise ^ 0xFFFFFFFFu) == 0xCBF43926u);

    // Uneven chunks with intermediate 0-length call
    uint32_t chunked = 0xFFFFFFFFu;
    chunked = Crc32Update(chunked, kStdVec, 3u);
    chunked = Crc32Update(chunked, kStdVec + 3u, 0u);
    chunked = Crc32Update(chunked, kStdVec + 3u, 2u);
    chunked = Crc32Update(chunked, kStdVec + 5u, 4u);
    CHECK((chunked ^ 0xFFFFFFFFu) == 0xCBF43926u);

    // Larger synthetic buffer consistency
    uint8_t buf[256];
    for (size_t i = 0u; i < sizeof(buf); i++) {
        buf[i] = (uint8_t)((i * 37u + 13u) & 0xFFu);
    }
    uint32_t full = Crc32Update(0xFFFFFFFFu, buf, sizeof(buf)) ^ 0xFFFFFFFFu;
    uint32_t split = 0xFFFFFFFFu;
    split = Crc32Update(split, buf, 73u);
    split = Crc32Update(split, buf + 73u, 100u);
    split = Crc32Update(split, buf + 173u, sizeof(buf) - 173u);
    CHECK((split ^ 0xFFFFFFFFu) == full);
}

static void TestFormatMilliValue(void) {
    char buf[64];

    CHECK(FormatMilliValue(0, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "0.000") == 0);

    CHECK(FormatMilliValue(1, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "0.001") == 0);

    CHECK(FormatMilliValue(50, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "0.050") == 0);

    CHECK(FormatMilliValue(1000, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "1.000") == 0);

    CHECK(FormatMilliValue(36500, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "36.500") == 0);

    CHECK(FormatMilliValue(-1, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-0.001") == 0);

    CHECK(FormatMilliValue(-50, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-0.050") == 0);

    CHECK(FormatMilliValue(-1000, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-1.000") == 0);

    CHECK(FormatMilliValue(-12345, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-12.345") == 0);

    CHECK(FormatMilliValue(INT64_MAX, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "9223372036854775.807") == 0);

    CHECK(FormatMilliValue(INT64_MIN, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-9223372036854775.808") == 0);

    // Invalid buffer handling
    CHECK(FormatMilliValue(0, NULL, sizeof(buf)) < 0);
    CHECK(FormatMilliValue(0, buf, 0u) < 0);
}

static void TestCopyFixedAscii(void) {
    char dst[8];
    const uint8_t src1[4] = { 'r', 'x', '8', '9' };
    CopyFixedAscii(dst, sizeof(dst), src1, sizeof(src1));
    CHECK(strcmp(dst, "rx89") == 0);

    const uint8_t src2[6] = { 'A', 0x01u, 'B', 0x7Fu, 'C', 0x00u };
    CopyFixedAscii(dst, sizeof(dst), src2, sizeof(src2));
    CHECK(strcmp(dst, "A?B?C") == 0);

    // Truncation to dstSize - 1 with NUL terminator
    char small[4];
    const uint8_t src3[6] = { 'h', 'i', '1', '6', '2', '0' };
    CopyFixedAscii(small, sizeof(small), src3, sizeof(src3));
    CHECK(strcmp(small, "hi1") == 0);
}

static void TestI2cAndSpiAbiStructs(void) {
    PLAT_I2C_INFO i2cInfo;
    memset(&i2cInfo, 0, sizeof(i2cInfo));
    i2cInfo.AbiVersion = PLAT_I2C_ABI_VERSION;
    i2cInfo.Size = (UINT32)sizeof(i2cInfo);
    i2cInfo.Flags = PLAT_I2C_FLAG_READY | PLAT_I2C_FLAG_HAS_FAST_MODE;
    CHECK(i2cInfo.Size == 104u);
    CHECK((i2cInfo.Flags & PLAT_I2C_FLAG_READY) != 0u);

    PLAT_I2C_SCAN_RESULT i2cScan;
    memset(&i2cScan, 0, sizeof(i2cScan));
    CHECK(sizeof(i2cScan.PresentBitmap) == 16u);
    CHECK(sizeof(i2cScan.SampleByte) == 128u);
    CHECK(sizeof(i2cScan.StatusPerAddr) == 128u);
    CHECK(sizeof(i2cScan) == 300u);

    PLAT_I2C_XFER i2cXfer;
    memset(&i2cXfer, 0, sizeof(i2cXfer));
    CHECK(sizeof(i2cXfer.TxData) == PLAT_I2C_MAX_XFER_BYTES);
    CHECK(sizeof(i2cXfer.RxData) == PLAT_I2C_MAX_XFER_BYTES);
    CHECK(sizeof(i2cXfer) == 152u);

    PLAT_SPI_INFO spiInfo;
    memset(&spiInfo, 0, sizeof(spiInfo));
    spiInfo.AbiVersion = PLAT_SPI_ABI_VERSION;
    spiInfo.Size = (UINT32)sizeof(spiInfo);
    spiInfo.Flags = PLAT_SPI_FLAG_READY | PLAT_SPI_FLAG_HAS_NATIVE_CS | PLAT_SPI_FLAG_FULL_DUPLEX;
    CHECK(spiInfo.Size == 108u);
    CHECK((spiInfo.Flags & PLAT_SPI_FLAG_FULL_DUPLEX) != 0u);

    PLAT_SPI_SCAN_RESULT spiScan;
    memset(&spiScan, 0, sizeof(spiScan));
    CHECK(sizeof(spiScan.Entries) == (size_t)PLAT_SPI_MAX_SCAN_CS * sizeof(PLAT_SPI_SCAN_ENTRY));
    CHECK(sizeof(spiScan) == 400u);

    PLAT_SPI_XFER spiXfer;
    memset(&spiXfer, 0, sizeof(spiXfer));
    CHECK(sizeof(spiXfer.TxData) == PLAT_SPI_MAX_XFER_BYTES);
    CHECK(sizeof(spiXfer.RxData) == PLAT_SPI_MAX_XFER_BYTES);
    CHECK(sizeof(spiXfer) == 540u);
}

static void TestPlatParseI2cRangeValid(void) {
    uint16_t start = 0xFFFFu;
    uint16_t end = 0xFFFFu;

    CHECK(PlatParseI2cRange("0x03-0x77", &start, &end));
    CHECK(start == 0x03u && end == 0x77u);

    CHECK(PlatParseI2cRange("3-119", &start, &end));
    CHECK(start == 3u && end == 119u);

    CHECK(PlatParseI2cRange("0x32", &start, &end));
    CHECK(start == 0x32u && end == 0x32u);

    CHECK(PlatParseI2cRange("0x00-0x7f", &start, &end));
    CHECK(start == 0x00u && end == 0x7Fu);

    CHECK(PlatParseI2cRange("0X00-0X7F", &start, &end));
    CHECK(start == 0x00u && end == 0x7Fu);

    CHECK(PlatParseI2cRange("0-127", &start, &end));
    CHECK(start == 0u && end == 127u);

    CHECK(PlatParseI2cRange("0", &start, &end));
    CHECK(start == 0u && end == 0u);

    CHECK(PlatParseI2cRange("127", &start, &end));
    CHECK(start == 127u && end == 127u);

    CHECK(PlatParseI2cRange("0x50-0x50", &start, &end));
    CHECK(start == 0x50u && end == 0x50u);

    CHECK(PlatParseI2cRange("0x08-119", &start, &end));
    CHECK(start == 8u && end == 119u);

    // Leading zeros in decimal must not fail as invalid octal (e.g. 08, 09)
    CHECK(PlatParseI2cRange("08-09", &start, &end));
    CHECK(start == 8u && end == 9u);
}

static void TestPlatParseI2cRangeInvalid(void) {
    uint16_t start = 0u;
    uint16_t end = 0u;

    // NULLs and empty
    CHECK(!PlatParseI2cRange(NULL, &start, &end));
    CHECK(!PlatParseI2cRange("0x03-0x77", NULL, &end));
    CHECK(!PlatParseI2cRange("0x03-0x77", &start, NULL));
    CHECK(!PlatParseI2cRange("", &start, &end));

    // Reversed range (start > end)
    CHECK(!PlatParseI2cRange("0x77-0x03", &start, &end));
    CHECK(!PlatParseI2cRange("50-49", &start, &end));

    // Out of 7-bit I2C range (> 0x7F)
    CHECK(!PlatParseI2cRange("0x80", &start, &end));
    CHECK(!PlatParseI2cRange("128", &start, &end));
    CHECK(!PlatParseI2cRange("0x00-0x80", &start, &end));
    CHECK(!PlatParseI2cRange("0x80-0x90", &start, &end));
    CHECK(!PlatParseI2cRange("0-128", &start, &end));

    // Malformed / negative / whitespace / extra dashes
    CHECK(!PlatParseI2cRange("-", &start, &end));
    CHECK(!PlatParseI2cRange("-1", &start, &end));
    CHECK(!PlatParseI2cRange("0x03-", &start, &end));
    CHECK(!PlatParseI2cRange("-0x77", &start, &end));
    CHECK(!PlatParseI2cRange("0x03--0x77", &start, &end));
    CHECK(!PlatParseI2cRange("0x03-0x10-0x77", &start, &end));
    CHECK(!PlatParseI2cRange("0x", &start, &end));
    CHECK(!PlatParseI2cRange("0x03-0x", &start, &end));
    CHECK(!PlatParseI2cRange("0x03 - 0x77", &start, &end));
    CHECK(!PlatParseI2cRange(" 0x03-0x77", &start, &end));
    CHECK(!PlatParseI2cRange("0x03-0x77 ", &start, &end));
    CHECK(!PlatParseI2cRange("abc", &start, &end));
    CHECK(!PlatParseI2cRange("0x1g", &start, &end));
    CHECK(!PlatParseI2cRange("+0x03-0x77", &start, &end));
}

static void TestPlatI2cBitmap(void) {
    uint8_t bm[16];
    memset(bm, 0, sizeof(bm));

    for (uint8_t a = 0u; a < 128u; a++) {
        CHECK(!PlatI2cBitmapGet(bm, a));
    }

    // Out-of-range and NULL safety
    CHECK(!PlatI2cBitmapGet(NULL, 0x32u));
    CHECK(!PlatI2cBitmapGet(bm, 128u));
    CHECK(!PlatI2cBitmapGet(bm, 255u));
    PlatI2cBitmapSet(NULL, 0x32u);
    PlatI2cBitmapSet(bm, 128u);
    PlatI2cBitmapSet(bm, 255u);
    for (size_t i = 0u; i < sizeof(bm); i++) {
        CHECK(bm[i] == 0u);
    }

    // Set specific addresses across byte boundaries
    static const uint8_t kSetAddrs[] = { 0x00u, 0x01u, 0x07u, 0x08u, 0x32u, 0x50u, 0x7Eu, 0x7Fu };
    for (size_t i = 0u; i < sizeof(kSetAddrs); i++) {
        PlatI2cBitmapSet(bm, kSetAddrs[i]);
    }

    // Verify exact bit pattern
    CHECK(bm[0] == (uint8_t)((1u << 0) | (1u << 1) | (1u << 7)));
    CHECK(bm[1] == (uint8_t)(1u << 0));
    CHECK(bm[0x32u >> 3] == (uint8_t)(1u << (0x32u & 7u)));
    CHECK(bm[15] == (uint8_t)((1u << 6) | (1u << 7)));

    for (uint8_t a = 0u; a < 128u; a++) {
        bool expected = false;
        for (size_t i = 0u; i < sizeof(kSetAddrs); i++) {
            if (kSetAddrs[i] == a) {
                expected = true;
                break;
            }
        }
        CHECK(PlatI2cBitmapGet(bm, a) == expected);
    }
}

static void TestPlatSpiJedecVendorName(void) {
    CHECK(strcmp(PlatSpiJedecVendorName(0xC8u), "GigaDevice") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0xEFu), "Winbond") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0xC2u), "Macronix") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x20u), "Micron/ST") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x01u), "Infineon/Spansion") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0xBFu), "Microchip/SST") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x9Du), "ISSI") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x1Fu), "Renesas/Atmel") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x85u), "Puya") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x5Eu), "Zbit") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x68u), "Boya") == 0);

    CHECK(strcmp(PlatSpiJedecVendorName(0x00u), "Unknown") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0xFFu), "Unknown") == 0);
    CHECK(strcmp(PlatSpiJedecVendorName(0x77u), "Unknown") == 0);
}

static void TestPlatSpiBufferIsAllByte(void) {
    static const uint8_t kAllFf[6] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu };
    static const uint8_t kAll00[4] = { 0x00u, 0x00u, 0x00u, 0x00u };
    static const uint8_t kDiffFirst[4] = { 0xFEu, 0xFFu, 0xFFu, 0xFFu };
    static const uint8_t kDiffMid[4] = { 0x00u, 0x01u, 0x00u, 0x00u };
    static const uint8_t kDiffLast[4] = { 0xFFu, 0xFFu, 0xFFu, 0x00u };
    static const uint8_t kSingle[1] = { 0xA5u };

    CHECK(PlatSpiBufferIsAllByte(kAllFf, sizeof(kAllFf), 0xFFu));
    CHECK(!PlatSpiBufferIsAllByte(kAllFf, sizeof(kAllFf), 0x00u));

    CHECK(PlatSpiBufferIsAllByte(kAll00, sizeof(kAll00), 0x00u));
    CHECK(!PlatSpiBufferIsAllByte(kAll00, sizeof(kAll00), 0xFFu));

    CHECK(!PlatSpiBufferIsAllByte(kDiffFirst, sizeof(kDiffFirst), 0xFFu));
    CHECK(!PlatSpiBufferIsAllByte(kDiffMid, sizeof(kDiffMid), 0x00u));
    CHECK(!PlatSpiBufferIsAllByte(kDiffLast, sizeof(kDiffLast), 0xFFu));

    CHECK(PlatSpiBufferIsAllByte(kSingle, sizeof(kSingle), 0xA5u));
    CHECK(!PlatSpiBufferIsAllByte(kSingle, sizeof(kSingle), 0x5Au));

    // Empty / NULL must return false
    CHECK(!PlatSpiBufferIsAllByte(kAllFf, 0u, 0xFFu));
    CHECK(!PlatSpiBufferIsAllByte(NULL, 4u, 0x00u));
    CHECK(!PlatSpiBufferIsAllByte(NULL, 0u, 0x00u));
}

static void TestPlatParseCsRangeValid(void) {
    uint32_t start = 99u;
    uint32_t end = 99u;

    CHECK(PlatParseCsRange("0", &start, &end));
    CHECK(start == 0u && end == 0u);

    CHECK(PlatParseCsRange("7", &start, &end));
    CHECK(start == 7u && end == 7u);

    CHECK(PlatParseCsRange("0-0", &start, &end));
    CHECK(start == 0u && end == 0u);

    CHECK(PlatParseCsRange("0-7", &start, &end));
    CHECK(start == 0u && end == 7u);

    CHECK(PlatParseCsRange("2-5", &start, &end));
    CHECK(start == 2u && end == 5u);

    CHECK(PlatParseCsRange("00-07", &start, &end));
    CHECK(start == 0u && end == 7u);
}

static void TestPlatParseCsRangeInvalid(void) {
    uint32_t start = 0u;
    uint32_t end = 0u;

    // NULLs and empty
    CHECK(!PlatParseCsRange(NULL, &start, &end));
    CHECK(!PlatParseCsRange("0-3", NULL, &end));
    CHECK(!PlatParseCsRange("0-3", &start, NULL));
    CHECK(!PlatParseCsRange("", &start, &end));

    // Reversed range (start > end)
    CHECK(!PlatParseCsRange("3-1", &start, &end));
    CHECK(!PlatParseCsRange("7-0", &start, &end));

    // Out of bounds (>= PLAT_SPI_MAX_SCAN_CS == 8)
    CHECK(!PlatParseCsRange("8", &start, &end));
    CHECK(!PlatParseCsRange("0-8", &start, &end));
    CHECK(!PlatParseCsRange("8-9", &start, &end));
    CHECK(!PlatParseCsRange("99", &start, &end));

    // Malformed / hex / signs / whitespace / extra dashes
    CHECK(!PlatParseCsRange("-", &start, &end));
    CHECK(!PlatParseCsRange("-1", &start, &end));
    CHECK(!PlatParseCsRange("0-", &start, &end));
    CHECK(!PlatParseCsRange("-3", &start, &end));
    CHECK(!PlatParseCsRange("0--3", &start, &end));
    CHECK(!PlatParseCsRange("0-2-4", &start, &end));
    CHECK(!PlatParseCsRange("0x0-0x3", &start, &end));
    CHECK(!PlatParseCsRange("0 - 3", &start, &end));
    CHECK(!PlatParseCsRange(" 0-3", &start, &end));
    CHECK(!PlatParseCsRange("0-3 ", &start, &end));
    CHECK(!PlatParseCsRange("+0-3", &start, &end));
    CHECK(!PlatParseCsRange("abc", &start, &end));
}

// Real D920S10 hardware DDR4 SPD Block 0 vector (I2C[2] 0x52, CRC16 = 0x3839)
static void FillRealD920S10Ddr4Block0(uint8_t buf[128]) {
    static const uint8_t kHead[48] = {
        0x23u, 0x11u, 0x0Cu, 0x02u, 0x85u, 0x21u, 0x00u, 0x08u,
        0x00u, 0x60u, 0x00u, 0x03u, 0x09u, 0x03u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x06u, 0x0Du, 0xF8u, 0x3Fu, 0x00u, 0x00u,
        0x6Eu, 0x6Eu, 0x6Eu, 0x11u, 0x00u, 0x6Eu, 0xF0u, 0x0Au,
        0x20u, 0x08u, 0x00u, 0x05u, 0x00u, 0xA8u, 0x18u, 0x28u,
        0x28u, 0x00u, 0x78u, 0x00u, 0x14u, 0x3Cu, 0x00u, 0x00u
    };
    static const uint8_t kTail[10] = {
        0x9Cu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xE7u, 0x00u,
        0x39u, 0x38u
    };
    memset(buf, 0, 128u);
    memcpy(buf, kHead, sizeof(kHead));
    memcpy(&buf[0x76], kTail, sizeof(kTail));
}

// Real D920S10 hardware SFP28 EEPROM Base ID vector (I2C[3] 0x50, CC_BASE = 0x22)
static void FillRealD920S10LuxshareSfp(uint8_t a0[256]) {
    static const uint8_t kBase[64] = {
        0x03u, 0x04u, 0x21u, 0x01u, 0x00u, 0x00u, 0x00u, 0x41u,
        0x04u, 0x80u, 0x00u, 0x06u, 0xFFu, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x03u, 0x00u, 0x4Cu, 0x55u, 0x58u, 0x53u,
        0x48u, 0x41u, 0x52u, 0x45u, 0x2Du, 0x49u, 0x43u, 0x54u,
        0x20u, 0x20u, 0x20u, 0x20u, 0x0Bu, 0x3Cu, 0x18u, 0xA0u,
        0x4Cu, 0x39u, 0x39u, 0x53u, 0x46u, 0x30u, 0x32u, 0x35u,
        0x2Du, 0x53u, 0x44u, 0x2Du, 0x52u, 0x20u, 0x20u, 0x20u,
        0x42u, 0x20u, 0x20u, 0x20u, 0x01u, 0x00u, 0x00u, 0x22u
    };
    memset(a0, 0, 256u);
    memcpy(a0, kBase, sizeof(kBase));
    // Extended ID fields (64..95): 25.75 Gbps (103 * 250 Mbps), serial, date, no DDM
    a0[66] = 103u;
    memcpy(&a0[68], "LS25G0001234    ", 16u);
    memcpy(&a0[84], "210615  ", 8u);
    a0[92] = 0x00u;
    a0[94] = 0x00u;
    a0[95] = PlatSfpSum8(&a0[64], 31u);
}

static void TestSpdCrc16(void) {
    static const uint8_t kStdVec[] = "123456789";

    CHECK(PlatSpdCrc16(NULL, 10u) == 0u);
    CHECK(PlatSpdCrc16(kStdVec, 0u) == 0u);
    // Standard CRC-16/XMODEM check value for "123456789" is 0x31C3
    CHECK(PlatSpdCrc16(kStdVec, 9u) == 0x31C3u);

    uint8_t d920[128];
    FillRealD920S10Ddr4Block0(d920);
    CHECK(PlatSpdCrc16(d920, 126u) == 0x3839u);
}

static void TestSpdLooksValidFilter(void) {
    uint8_t zeros[256];
    uint8_t ones[256];
    memset(zeros, 0x00, sizeof(zeros));
    memset(ones, 0xFF, sizeof(ones));

    CHECK(!PlatSpdLooksValid(NULL, 256u));
    CHECK(!PlatSpdLooksValid(zeros, 127u));
    CHECK(!PlatSpdLooksValid(zeros, sizeof(zeros)));
    CHECK(!PlatSpdLooksValid(ones, sizeof(ones)));

    // Real Luxshare SFP EEPROM must NOT be mistaken for SPD
    uint8_t sfp[256];
    FillRealD920S10LuxshareSfp(sfp);
    CHECK(!PlatSpdLooksValid(sfp, sizeof(sfp)));

    // Real D920S10 DDR4 SPD Block 0 is valid
    uint8_t d920[256];
    memset(d920, 0, sizeof(d920));
    FillRealD920S10Ddr4Block0(d920);
    CHECK(PlatSpdLooksValid(d920, 128u));
    CHECK(PlatSpdLooksValid(d920, 256u));

    // Corrupt 1 bit -> CRC mismatch -> rejected
    uint8_t badCrc[128];
    memcpy(badCrc, d920, 128u);
    badCrc[18] ^= 0x01u;
    CHECK(!PlatSpdLooksValid(badCrc, 128u));

    // Invalid DDR4 module type (0x00 or 0x07 or 0x0F) even with recomputed CRC -> rejected
    uint8_t badMt[128];
    memcpy(badMt, d920, 128u);
    badMt[3] = 0x07u;
    uint16_t crc = PlatSpdCrc16(badMt, 126u);
    badMt[126] = (uint8_t)(crc & 0xFFu);
    badMt[127] = (uint8_t)(crc >> 8);
    CHECK(!PlatSpdLooksValid(badMt, 128u));

    // DDR3 SPD valid with 117-byte CRC coverage (byte 0 bit 7 = 1)
    uint8_t ddr3[256];
    memset(ddr3, 0, sizeof(ddr3));
    ddr3[0] = 0x92u; // CRC covers 0..116, 176B used, 256B total
    ddr3[1] = 0x11u;
    ddr3[2] = PLAT_SPD_DRAM_DDR3;
    ddr3[3] = 0x01u; // RDIMM
    ddr3[4] = 0x04u; // 4Gb
    ddr3[10] = 0x01u;
    ddr3[11] = 0x08u; // MTB = 1/8 ns = 125 ps
    ddr3[12] = 0x0Au; // tCKmin = 1250 ps
    ddr3[120] = 0x20u; // outside 117-byte CRC
    crc = PlatSpdCrc16(ddr3, 117u);
    ddr3[126] = (uint8_t)(crc & 0xFFu);
    ddr3[127] = (uint8_t)(crc >> 8);
    CHECK(PlatSpdLooksValid(ddr3, 128u));

    // Same DDR3 with bit 7 = 0 (126-byte CRC) must fail until recomputed over 0..125
    ddr3[0] = 0x12u;
    CHECK(!PlatSpdLooksValid(ddr3, 128u));
    crc = PlatSpdCrc16(ddr3, 126u);
    ddr3[126] = (uint8_t)(crc & 0xFFu);
    ddr3[127] = (uint8_t)(crc >> 8);
    CHECK(PlatSpdLooksValid(ddr3, 128u));
}

static void TestSpdParseDdr4RealD920S10(void) {
    uint8_t raw[512];
    memset(raw, 0, sizeof(raw));
    FillRealD920S10Ddr4Block0(raw);

    // Block 1 (128..255) with valid CRC16
    raw[128] = 0x11u;
    raw[129] = 0x01u;
    uint16_t b1Crc = PlatSpdCrc16(&raw[128], 126u);
    raw[254] = (uint8_t)(b1Crc & 0xFFu);
    raw[255] = (uint8_t)(b1Crc >> 8);

    // Page 1 (256..511): SK Hynix module + SK Hynix DRAM, 2021-W35
    raw[320] = 0x80u; // bank 0 (odd parity bit set)
    raw[321] = 0xADu; // SK Hynix
    raw[323] = 0x21u; // Year 2021 BCD
    raw[324] = 0x35u; // Week 35 BCD
    raw[325] = 0x12u;
    raw[326] = 0x34u;
    raw[327] = 0x56u;
    raw[328] = 0x78u;
    memcpy(&raw[329], "HMA82GU6CJR8N-VK    ", 20u);
    raw[350] = 0x80u;
    raw[351] = 0xADu;

    PLAT_SPD_INFO info;
    CHECK(PlatSpdParse(raw, sizeof(raw), &info));
    CHECK(info.DramType == PLAT_SPD_DRAM_DDR4);
    CHECK(strcmp(PlatSpdDramTypeName(info.DramType), "DDR4") == 0);
    CHECK(info.SpdRevMajor == 1u && info.SpdRevMinor == 1u);
    CHECK(strcmp(PlatSpdModuleTypeName(info.DramType, info.ModuleTypeCode), "UDIMM") == 0);
    CHECK(info.DieDensityMb == 8192u);
    CHECK(info.PrimaryBusWidth == 64u);
    CHECK(info.DeviceWidth == 8u);
    CHECK(info.Ranks == 2u);
    CHECK(info.DieCount == 1u);
    CHECK(!info.HasEcc && info.EccBits == 0u);
    CHECK(info.TotalCapacityMiB == 16384u);
    CHECK(info.TCkMinPs == 750);
    CHECK(info.DataRateMTs == 2666u);
    CHECK(info.TAaMinPs == 13750);
    CHECK(info.TRcdMinPs == 13750);
    CHECK(info.TRpMinPs == 13750);
    CHECK(info.TRasMinPs == 32000);
    CHECK(info.ClCycles == 19u);
    CHECK(info.TRcdCycles == 19u);
    CHECK(info.TRpCycles == 19u);
    CHECK(info.TRasCycles == 43u);
    CHECK(info.VoltageMilliV == 1200u);
    CHECK(!info.HasThermalSensor);
    CHECK(info.Block0CrcOk);
    CHECK(info.Block0CrcStored == 0x3839u);
    CHECK(info.Block0CrcComputed == 0x3839u);
    CHECK(info.HasBlock1Crc && info.Block1CrcOk);
    CHECK(info.HasPage1);
    CHECK(info.ModuleMfrBank == 0u && info.ModuleMfrId == 0xADu);
    CHECK(strcmp(PlatSpdJep106Name(info.ModuleMfrBank, info.ModuleMfrId), "SK Hynix") == 0);
    CHECK(info.DramMfrBank == 0u && info.DramMfrId == 0xADu);
    CHECK(info.HasMfgDate && info.MfgYear == 2021u && info.MfgWeek == 35u);
    CHECK(strcmp(info.SerialNumber, "12345678") == 0);
    CHECK(strcmp(info.PartNumber, "HMA82GU6CJR8N-VK") == 0);
}

static void TestSpdParseDdr4Variants(void) {
    // 1. 256 GiB 3DS ECC DDR4-3200 RDIMM (16Gb x4, 2R, 4H 3DS, thermal sensor)
    uint8_t rdimm[512];
    memset(rdimm, 0, sizeof(rdimm));
    rdimm[0] = 0x23u;
    rdimm[1] = 0x11u;
    rdimm[2] = PLAT_SPD_DRAM_DDR4;
    rdimm[3] = 0x01u; // RDIMM
    rdimm[4] = 0x86u; // 16Gb die
    rdimm[6] = 0xB2u; // Non-monolithic, dieCount=4 (bits[6:4]=3), signal loading=2 (3DS)
    rdimm[11] = 0x03u; // 1.2V
    rdimm[12] = 0x08u; // 2 ranks, x4 device
    rdimm[13] = 0x0Bu; // 64-bit primary + 8-bit ECC
    rdimm[14] = 0x80u; // Thermal sensor present
    rdimm[18] = 0x05u; // tCKmin = 5 * 125 = 625 ps (DDR4-3200)
    rdimm[24] = 0x6Eu; // tAAmin = 13750 ps -> CL22
    rdimm[25] = 0x6Eu; // tRCDmin = 13750 ps -> 22
    rdimm[26] = 0x6Eu; // tRPmin = 13750 ps -> 22
    rdimm[27] = 0x11u; // tRASmin high = 1
    rdimm[28] = 0x00u; // tRASmin = 0x100 * 125 = 32000 ps -> 52
    uint16_t crc = PlatSpdCrc16(rdimm, 126u);
    rdimm[126] = (uint8_t)(crc & 0xFFu);
    rdimm[127] = (uint8_t)(crc >> 8);
    // Invalid BCD date in Page 1 -> HasMfgDate must be false
    rdimm[320] = 0x80u;
    rdimm[321] = 0xCEu; // Samsung
    rdimm[323] = 0xFFu;
    rdimm[324] = 0x99u;
    memcpy(&rdimm[329], "M393AAK40B42-CWE    ", 20u);

    PLAT_SPD_INFO info;
    CHECK(PlatSpdParse(rdimm, sizeof(rdimm), &info));
    CHECK(strcmp(PlatSpdModuleTypeName(info.DramType, info.ModuleTypeCode), "RDIMM") == 0);
    CHECK(info.DieDensityMb == 16384u);
    CHECK(info.DeviceWidth == 4u);
    CHECK(info.Ranks == 2u);
    CHECK(info.DieCount == 4u);
    CHECK(info.HasEcc && info.EccBits == 8u);
    CHECK(info.HasThermalSensor);
    CHECK(info.TotalCapacityMiB == 262144u);
    CHECK(info.DataRateMTs == 3200u);
    CHECK(info.ClCycles == 22u && info.TRcdCycles == 22u && info.TRpCycles == 22u && info.TRasCycles == 52u);
    CHECK(info.HasPage1 && !info.HasMfgDate);
    CHECK(strcmp(PlatSpdJep106Name(info.ModuleMfrBank, info.ModuleMfrId), "Samsung") == 0);
    CHECK(strcmp(info.PartNumber, "M393AAK40B42-CWE") == 0);

    // 2. DDR4-2400 with negative FTB (-42 ps -> tCK = 833 ps) & Page 0 only (256B)
    rdimm[18] = 0x07u;         // 875 ps
    rdimm[125] = (uint8_t)-42; // 833 ps -> DDR4-2400
    rdimm[24] = 0x72u;         // 114 * 125 = 14250 ps
    rdimm[123] = (uint8_t)-90; // 14160 ps -> CL17
    crc = PlatSpdCrc16(rdimm, 126u);
    rdimm[126] = (uint8_t)(crc & 0xFFu);
    rdimm[127] = (uint8_t)(crc >> 8);
    CHECK(PlatSpdParse(rdimm, 256u, &info));
    CHECK(info.TCkMinPs == 833);
    CHECK(info.DataRateMTs == 2400u);
    CHECK(info.ClCycles == 17u);
    CHECK(!info.HasPage1);

    // 3. DDR4-2133 with negative FTB (-62 ps -> tCK = 938 ps) & reserved bit 5 in Byte 13 (non-ECC)
    rdimm[13] = 0x23u;         // Primary 64-bit, bits[4:3]=0 (no ECC), bit 5 reserved
    rdimm[18] = 0x08u;         // 1000 ps
    rdimm[125] = (uint8_t)-62; // 938 ps -> DDR4-2133
    crc = PlatSpdCrc16(rdimm, 126u);
    rdimm[126] = (uint8_t)(crc & 0xFFu);
    rdimm[127] = (uint8_t)(crc >> 8);
    CHECK(PlatSpdParse(rdimm, 256u, &info));
    CHECK(info.TCkMinPs == 938);
    CHECK(info.DataRateMTs == 2133u);
    CHECK(!info.HasEcc && info.EccBits == 0u);

    // 4. Direct NULL / short-buffer guards on PlatSpdParseDdr4 & PlatSpdParseDdr3
    CHECK(!PlatSpdParseDdr4(NULL, 256u, &info));
    CHECK(!PlatSpdParseDdr4(rdimm, 256u, NULL));
    CHECK(!PlatSpdParseDdr4(rdimm, 127u, &info));
    CHECK(!PlatSpdParseDdr3(NULL, 256u, &info));
    CHECK(!PlatSpdParseDdr3(rdimm, 256u, NULL));
    CHECK(!PlatSpdParseDdr3(rdimm, 127u, &info));
}

static void TestSpdParseDdr3(void) {
    uint8_t ddr3[256];
    memset(ddr3, 0, sizeof(ddr3));
    ddr3[0] = 0x92u; // CRC over 0..116
    ddr3[1] = 0x13u; // SPD rev 1.3
    ddr3[2] = PLAT_SPD_DRAM_DDR3;
    ddr3[3] = 0x01u; // RDIMM
    ddr3[4] = 0x04u; // 4Gb die
    ddr3[6] = 0x02u; // 1.35V (DDR3L)
    ddr3[7] = 0x09u; // 2 ranks, x8
    ddr3[8] = 0x0Bu; // 64-bit + 8-bit ECC
    ddr3[9] = 0x11u; // FTB = 1/1 ps
    ddr3[10] = 0x01u;
    ddr3[11] = 0x08u; // MTB = 1/8 ns = 125 ps
    ddr3[12] = 0x0Au; // tCKmin = 1250 ps -> DDR3-1600
    ddr3[16] = 0x6Eu; // tAAmin = 13750 ps -> CL11
    ddr3[18] = 0x6Eu; // tRCDmin = 13750 ps -> 11
    ddr3[20] = 0x6Eu; // tRPmin = 13750 ps -> 11
    ddr3[21] = 0x11u;
    ddr3[22] = 0x18u; // tRASmin = 0x118 * 125 = 35000 ps -> 28
    ddr3[32] = 0x80u; // Thermal sensor
    ddr3[117] = 0x80u;
    ddr3[118] = 0x2Cu; // Micron
    ddr3[120] = 0x16u; // 2016
    ddr3[121] = 0x42u; // W42
    ddr3[122] = 0xAAu;
    ddr3[123] = 0xBBu;
    ddr3[124] = 0xCCu;
    ddr3[125] = 0xDDu;
    uint16_t crc = PlatSpdCrc16(ddr3, 117u);
    ddr3[126] = (uint8_t)(crc & 0xFFu);
    ddr3[127] = (uint8_t)(crc >> 8);
    memcpy(&ddr3[128], "MT18KSF1G72PDZ-1G6", 18u);
    ddr3[148] = 0x80u;
    ddr3[149] = 0x2Cu;

    PLAT_SPD_INFO info;
    CHECK(PlatSpdParse(ddr3, sizeof(ddr3), &info));
    CHECK(info.DramType == PLAT_SPD_DRAM_DDR3);
    CHECK(strcmp(PlatSpdDramTypeName(info.DramType), "DDR3") == 0);
    CHECK(info.SpdRevMajor == 1u && info.SpdRevMinor == 3u);
    CHECK(strcmp(PlatSpdModuleTypeName(info.DramType, info.ModuleTypeCode), "RDIMM") == 0);
    CHECK(info.TotalCapacityMiB == 8192u);
    CHECK(info.HasEcc && info.EccBits == 8u);
    CHECK(info.HasThermalSensor);
    CHECK(info.VoltageMilliV == 1350u);
    CHECK(info.DataRateMTs == 1600u);
    CHECK(info.ClCycles == 11u && info.TRcdCycles == 11u && info.TRpCycles == 11u && info.TRasCycles == 28u);
    CHECK(info.Block0CrcOk);
    CHECK(info.HasPage1);
    CHECK(strcmp(PlatSpdJep106Name(info.ModuleMfrBank, info.ModuleMfrId), "Micron") == 0);
    CHECK(info.HasMfgDate && info.MfgYear == 2016u && info.MfgWeek == 42u);
    CHECK(strcmp(info.SerialNumber, "AABBCCDD") == 0);
    CHECK(strcmp(info.PartNumber, "MT18KSF1G72PDZ-1G6") == 0);

    // DDR3 Byte 3 0x08 vs 0x09 (JESD21-C Annex K) vs DDR4 (Annex L)
    CHECK(strcmp(PlatSpdModuleTypeName(PLAT_SPD_DRAM_DDR3, 0x08u), "72b-SO-UDIMM") == 0);
    CHECK(strcmp(PlatSpdModuleTypeName(PLAT_SPD_DRAM_DDR3, 0x09u), "72b-SO-RDIMM") == 0);
    CHECK(strcmp(PlatSpdModuleTypeName(PLAT_SPD_DRAM_DDR4, 0x08u), "72b-SO-RDIMM") == 0);
    CHECK(strcmp(PlatSpdModuleTypeName(PLAT_SPD_DRAM_DDR4, 0x09u), "72b-SO-UDIMM") == 0);

    // DDR3 Byte 8 reserved bit 5 set with bits[4:3]=0 must NOT report ECC
    ddr3[8] = 0x23u;
    crc = PlatSpdCrc16(ddr3, 117u);
    ddr3[126] = (uint8_t)(crc & 0xFFu);
    ddr3[127] = (uint8_t)(crc >> 8);
    CHECK(PlatSpdParse(ddr3, sizeof(ddr3), &info));
    CHECK(!info.HasEcc && info.EccBits == 0u);
}

static void TestSpdJep106Lookup(void) {
    CHECK(strcmp(PlatSpdJep106Name(0u, 0xCEu), "Samsung") == 0);
    CHECK(strcmp(PlatSpdJep106Name(0u, 0xADu), "SK Hynix") == 0);
    CHECK(strcmp(PlatSpdJep106Name(0u, 0x2Cu), "Micron") == 0);
    CHECK(strcmp(PlatSpdJep106Name(0u, 0x10u), "NEC") == 0);
    CHECK(strcmp(PlatSpdJep106Name(1u, 0x98u), "Kingston") == 0);
    CHECK(strcmp(PlatSpdJep106Name(1u, 0x40u), "Viking") == 0);
    CHECK(strcmp(PlatSpdJep106Name(2u, 0x9Eu), "Corsair") == 0);
    CHECK(strcmp(PlatSpdJep106Name(3u, 0x0Bu), "Nanya") == 0);
    CHECK(strcmp(PlatSpdJep106Name(3u, 0x25u), "Kingmax") == 0);
    CHECK(strcmp(PlatSpdJep106Name(4u, 0x23u), "Renesas") == 0);
    CHECK(strcmp(PlatSpdJep106Name(4u, 0x43u), "Ramaxel") == 0);
    CHECK(strcmp(PlatSpdJep106Name(4u, 0xCBu), "ADATA") == 0);
    CHECK(strcmp(PlatSpdJep106Name(4u, 0xCDu), "G.Skill") == 0);
    CHECK(strcmp(PlatSpdJep106Name(10u, 0x91u), "CXMT") == 0);

    // Previously wrong or unknown codes must return Unknown
    CHECK(strcmp(PlatSpdJep106Name(2u, 0x0Bu), "Unknown") == 0);
    CHECK(strcmp(PlatSpdJep106Name(2u, 0x25u), "Unknown") == 0);
    CHECK(strcmp(PlatSpdJep106Name(9u, 0xC1u), "Unknown") == 0);
    CHECK(strcmp(PlatSpdJep106Name(10u, 0xC1u), "Unknown") == 0);
    CHECK(strcmp(PlatSpdJep106Name(15u, 0x01u), "Unknown") == 0);
}

static void TestSpdAndSfpAllowedAddrs(void) {
    // SPD strictly allows 0x50..0x57 and blocks EE1004 0x30..0x37 and all others
    for (uint16_t a = 0u; a <= 0x7Fu; a++) {
        bool expectSpd = (a >= 0x50u && a <= 0x57u);
        CHECK(PlatSpdIsAllowedAddr(a) == expectSpd);
    }
    CHECK(!PlatSpdIsAllowedAddr(0x80u));

    // SFP blocks EE1004 write-protect/page range 0x30..0x37 and >0x7F
    for (uint16_t a = 0x30u; a <= 0x37u; a++) {
        CHECK(!PlatSfpIsAllowedAddr(a));
    }
    CHECK(PlatSfpIsAllowedAddr(0x50u));
    CHECK(PlatSfpIsAllowedAddr(0x2Fu));
    CHECK(PlatSfpIsAllowedAddr(0x38u));
    CHECK(!PlatSfpIsAllowedAddr(0x80u));
}

static void TestSfpLooksValidFilter(void) {
    uint8_t zeros[256];
    uint8_t ones[256];
    memset(zeros, 0x00, sizeof(zeros));
    memset(ones, 0xFF, sizeof(ones));

    CHECK(!PlatSfpLooksValid(NULL, 256u));
    CHECK(!PlatSfpLooksValid(zeros, 95u));
    CHECK(!PlatSfpLooksValid(zeros, sizeof(zeros)));
    CHECK(!PlatSfpLooksValid(ones, sizeof(ones)));

    // Real DDR4 SPD must NOT be mistaken for SFP
    uint8_t ddr4[256];
    memset(ddr4, 0, sizeof(ddr4));
    FillRealD920S10Ddr4Block0(ddr4);
    CHECK(!PlatSfpLooksValid(ddr4, sizeof(ddr4)));

    // Real Luxshare SFP28 EEPROM is valid
    uint8_t sfp[256];
    FillRealD920S10LuxshareSfp(sfp);
    CHECK(PlatSfpLooksValid(sfp, 96u));
    CHECK(PlatSfpLooksValid(sfp, 256u));

    // Bad ext identifier -> rejected
    uint8_t badExtId[256];
    memcpy(badExtId, sfp, sizeof(sfp));
    badExtId[1] = 0x00u;
    badExtId[63] = PlatSfpSum8(badExtId, 63u);
    CHECK(!PlatSfpLooksValid(badExtId, sizeof(badExtId)));

    // Bad CC_BASE -> rejected
    uint8_t badBase[256];
    memcpy(badBase, sfp, sizeof(sfp));
    badBase[63] ^= 0x01u;
    CHECK(!PlatSfpLooksValid(badBase, sizeof(badBase)));

    // Bad CC_EXT -> rejected
    uint8_t badExt[256];
    memcpy(badExt, sfp, sizeof(sfp));
    badExt[95] ^= 0x01u;
    CHECK(!PlatSfpLooksValid(badExt, sizeof(badExt)));

    // Valid SFF-8636 QSFP28
    uint8_t qsfp[256];
    memset(qsfp, 0, sizeof(qsfp));
    qsfp[0] = PLAT_SFP_ID_QSFP28;
    qsfp[128] = PLAT_SFP_ID_QSFP28;
    qsfp[130] = 0x07u; // LC
    qsfp[191] = PlatSfpSum8(&qsfp[128], 63u);
    qsfp[223] = PlatSfpSum8(&qsfp[192], 31u);
    CHECK(!PlatSfpLooksValid(qsfp, 223u));
    CHECK(PlatSfpLooksValid(qsfp, 224u));
    CHECK(PlatSfpLooksValid(qsfp, 256u));
    qsfp[191] ^= 0x01u;
    CHECK(!PlatSfpLooksValid(qsfp, 256u));
}

static void TestSfpParseRealD920S10LuxshareDac(void) {
    uint8_t a0[256];
    FillRealD920S10LuxshareSfp(a0);

    PLAT_SFP_INFO info;
    CHECK(PlatSfpParseSff8472(a0, sizeof(a0), NULL, 0u, &info));
    CHECK(info.Identifier == PLAT_SFP_ID_SFP);
    CHECK(strcmp(PlatSfpIdentifierName(info.Identifier), "SFP/SFP+/SFP28") == 0);
    CHECK(info.Connector == 0x21u);
    CHECK(strcmp(PlatSfpConnectorName(info.Connector), "Copper Pigtail") == 0);
    CHECK(info.NominalBitrateMbps == 25750u);
    CHECK(info.IsCopper);
    CHECK(!info.IsActiveCable);
    CHECK(info.WavelengthNm == 0u);
    CHECK(info.LengthCopperM == 3u);
    CHECK(info.LengthOm4M == 0u);
    CHECK(strcmp(info.VendorName, "LUXSHARE-ICT") == 0);
    CHECK(info.VendorOui[0] == 0x3Cu && info.VendorOui[1] == 0x18u && info.VendorOui[2] == 0xA0u);
    CHECK(strcmp(info.PartNumber, "L99SF025-SD-R") == 0);
    CHECK(strcmp(info.VendorRev, "B") == 0);
    CHECK(info.ExtSpecCode == 0x0Bu);
    CHECK(strcmp(info.SerialNumber, "LS25G0001234") == 0);
    CHECK(strcmp(info.DateCode, "210615") == 0);
    CHECK(info.CcBaseOk && info.CcBaseStored == 0x22u);
    CHECK(info.CcExtOk);
    CHECK(!info.DdmImplemented && !info.DdmValid);
}

static void TestSfpParseOpticalWithDdm(void) {
    uint8_t a0[256];
    uint8_t a2[256];
    memset(a0, 0, sizeof(a0));
    memset(a2, 0, sizeof(a2));

    a0[0] = PLAT_SFP_ID_SFP;
    a0[1] = 0x04u;
    a0[2] = 0x07u; // LC
    a0[3] = 0x10u; // 10GBASE-SR
    a0[12] = 103u; // 10300 Mbps
    a0[16] = 8u;   // OM2 80m
    a0[18] = 15u;  // OM4 150m (optical Byte 18 = 10m units, NOT copper!)
    a0[19] = 30u;  // OM3 300m
    memcpy(&a0[20], "FINISAR CORP.   ", 16u);
    a0[37] = 0x00u; a0[38] = 0x90u; a0[39] = 0x65u;
    memcpy(&a0[40], "FTLX8574D3BCL   ", 16u);
    memcpy(&a0[56], "A   ", 4u);
    a0[60] = 0x03u; a0[61] = 0x52u; // 850 nm
    a0[63] = PlatSfpSum8(a0, 63u);

    memcpy(&a0[68], "FN12345678      ", 16u);
    memcpy(&a0[84], "220110  ", 8u);
    a0[92] = 0x60u; // DDM implemented + internally calibrated
    a0[94] = 0x05u; // SFF-8472 Rev 11.0
    a0[95] = PlatSfpSum8(&a0[64], 31u);

    // A2h DDM values
    // Temp = 35.25 C = 0x2340 (35*256 + 64 = 9024)
    a2[96] = 0x23u; a2[97] = 0x40u;
    // Vcc = 3.3000 V = 33000 = 0x80E8
    a2[98] = 0x80u; a2[99] = 0xE8u;
    // TxBias = 6.000 mA = 3000 * 2 uA = 0x0BB8
    a2[100] = 0x0Bu; a2[101] = 0xB8u;
    // TxPower = 0.5000 mW = 5000 * 0.1 uW = 0x1388 (-3.010 dBm)
    a2[102] = 0x13u; a2[103] = 0x88u;
    // RxPower = 1.0000 mW = 10000 * 0.1 uW = 0x2710 (0.000 dBm)
    a2[104] = 0x27u; a2[105] = 0x10u;
    a2[110] = 0x06u; // TX_FAULT + RX_LOS
    a2[112] = 0x80u; a2[113] = 0x01u;
    a2[116] = 0x40u; a2[117] = 0x02u;

    PLAT_SFP_INFO info;
    CHECK(PlatSfpParseSff8472(a0, sizeof(a0), a2, sizeof(a2), &info));
    CHECK(!info.IsCopper);
    CHECK(info.WavelengthNm == 850u);
    CHECK(info.NominalBitrateMbps == 10300u);
    CHECK(info.LengthCopperM == 0u);
    CHECK(info.LengthOm4M == 150u);
    CHECK(info.LengthOm2_10m == 8u && info.LengthOm3_10m == 30u);
    CHECK(strcmp(info.VendorName, "FINISAR CORP.") == 0);
    CHECK(strcmp(info.PartNumber, "FTLX8574D3BCL") == 0);
    CHECK(info.DdmImplemented && info.DdmInternalCal && !info.DdmExternalCal);
    CHECK(info.DdmValid);
    CHECK(info.TempMilliC == 35250);
    CHECK(info.VccUv == 3300000u);
    CHECK(info.TxBiasUa == 6000u);
    CHECK(info.TxPowerTenthUw == 5000u);
    CHECK(info.RxPowerTenthUw == 10000u);
    CHECK(info.TxPowerMilliDbm >= -3012 && info.TxPowerMilliDbm <= -3008);
    CHECK(info.RxPowerMilliDbm >= -2 && info.RxPowerMilliDbm <= 2);
    CHECK(info.StatusCtrl == 0x06u);
    CHECK(info.AlarmFlags == 0x8001u);
    CHECK(info.WarningFlags == 0x4002u);

    // Negative temperature (-4.5 C = -1152 = 0xFB80) & 0 RxPower (-inf dBm)
    a2[96] = 0xFBu; a2[97] = 0x80u;
    a2[104] = 0x00u; a2[105] = 0x00u;
    CHECK(PlatSfpParseSff8472(a0, sizeof(a0), a2, sizeof(a2), &info));
    CHECK(info.TempMilliC == -4500);
    CHECK(info.RxPowerMilliDbm == PLAT_SFP_DBM_NEG_INF);

    // External calibration only -> DdmValid must be false
    a0[92] = 0x50u;
    a0[95] = PlatSfpSum8(&a0[64], 31u);
    CHECK(PlatSfpParseSff8472(a0, sizeof(a0), a2, sizeof(a2), &info));
    CHECK(info.DdmImplemented && info.DdmExternalCal && !info.DdmInternalCal);
    CHECK(!info.DdmValid);

    // DdmAddrChangeReq set (a0[92] = 0x64) -> DdmValid must be false
    a0[92] = 0x64u;
    a0[95] = PlatSfpSum8(&a0[64], 31u);
    CHECK(PlatSfpParseSff8472(a0, sizeof(a0), a2, sizeof(a2), &info));
    CHECK(info.DdmImplemented && info.DdmInternalCal && info.DdmAddrChangeReq);
    CHECK(!info.DdmValid);

    // Extended bitrate edge case: a0[12] == 0xFF and a0[66] == 0 -> NominalBitrateMbps == 0
    a0[12] = 0xFFu;
    a0[63] = PlatSfpSum8(a0, 63u);
    a0[66] = 0u;
    a0[95] = PlatSfpSum8(&a0[64], 31u);
    CHECK(PlatSfpParseSff8472(a0, sizeof(a0), NULL, 0u, &info));
    CHECK(info.NominalBitrateMbps == 0u);
}

static void TestSfpParseSff8636Qsfp28(void) {
    uint8_t a0[256];
    memset(a0, 0, sizeof(a0));
    a0[0] = PLAT_SFP_ID_QSFP28;
    // Lower page DDM: Temp = 40.0 C (0x2800), Vcc = 3.2500 V (32500 = 0x7EF4)
    a0[22] = 0x28u; a0[23] = 0x00u;
    a0[26] = 0x7Eu; a0[27] = 0xF4u;

    // Upper page 00h (128..255)
    a0[128] = PLAT_SFP_ID_QSFP28;
    a0[130] = 0x07u; // LC
    a0[140] = 0xFFu; // Extended bitrate in byte 222
    a0[142] = 10u;   // 10 km SMF
    a0[146] = 50u;   // OM4 100 m (optical Byte 146 = 2 m units, NOT copper!)
    memcpy(&a0[148], "MELLANOX        ", 16u);
    a0[165] = 0x00u; a0[166] = 0x02u; a0[167] = 0xC9u;
    memcpy(&a0[168], "MMA1L10-CR      ", 16u);
    a0[184] = 'A'; a0[185] = '1';
    // Wavelength 1310 nm = 26200 * 0.05 nm = 0x6658
    a0[186] = 0x66u; a0[187] = 0x58u;
    a0[191] = PlatSfpSum8(&a0[128], 63u);

    a0[192] = 0x03u; // 100GBASE-LR4
    memcpy(&a0[196], "MT2001X00001    ", 16u);
    memcpy(&a0[212], "200105  ", 8u);
    a0[222] = 103u;  // 25750 Mbps per lane
    a0[223] = PlatSfpSum8(&a0[192], 31u);

    PLAT_SFP_INFO info;
    CHECK(PlatSfpParse(a0, sizeof(a0), NULL, 0u, &info));
    CHECK(info.Identifier == PLAT_SFP_ID_QSFP28);
    CHECK(strcmp(PlatSfpIdentifierName(info.Identifier), "QSFP28") == 0);
    CHECK(strcmp(PlatSfpConnectorName(info.Connector), "LC") == 0);
    CHECK(info.NominalBitrateMbps == 25750u);
    CHECK(info.IsQsfp);
    CHECK(!info.IsCopper);
    CHECK(info.LengthCopperM == 0u);
    CHECK(info.LengthOm4M == 100u);
    CHECK(info.LengthSmfKm == 10u);
    CHECK(info.WavelengthNm == 1310u);
    CHECK(info.ExtSpecCode == 0x03u);
    CHECK(strcmp(info.VendorName, "MELLANOX") == 0);
    CHECK(strcmp(info.PartNumber, "MMA1L10-CR") == 0);
    CHECK(strcmp(info.VendorRev, "A1") == 0);
    CHECK(strcmp(info.SerialNumber, "MT2001X00001") == 0);
    CHECK(strcmp(info.DateCode, "200105") == 0);
    CHECK(info.CcBaseOk && info.CcExtOk);
    CHECK(info.DdmValid);
    CHECK(info.TempMilliC == 40000);
    CHECK(info.VccUv == 3250000u);

    // SFF-8636 extended bitrate edge case: a0[140] == 0xFF and a0[222] == 0 -> 0 Mbps
    a0[222] = 0u;
    a0[223] = PlatSfpSum8(&a0[192], 31u);
    CHECK(PlatSfpParse(a0, sizeof(a0), NULL, 0u, &info));
    CHECK(info.NominalBitrateMbps == 0u);
}

static void TestSfpTenthUwToMilliDbm(void) {
    CHECK(PlatSfpTenthUwToMilliDbm(0u) == PLAT_SFP_DBM_NEG_INF);
    CHECK(PlatSfpTenthUwToMilliDbm(1u) == -40000);
    CHECK(PlatSfpTenthUwToMilliDbm(10u) == -30000);
    CHECK(PlatSfpTenthUwToMilliDbm(100u) == -20000);
    CHECK(PlatSfpTenthUwToMilliDbm(1000u) == -10000);
    CHECK(PlatSfpTenthUwToMilliDbm(5000u) >= -3012 && PlatSfpTenthUwToMilliDbm(5000u) <= -3008);
    CHECK(PlatSfpTenthUwToMilliDbm(10000u) == 0);
    CHECK(PlatSfpTenthUwToMilliDbm(20000u) >= 3008 && PlatSfpTenthUwToMilliDbm(20000u) <= 3012);
    CHECK(PlatSfpTenthUwToMilliDbm(65535u) >= 8163 && PlatSfpTenthUwToMilliDbm(65535u) <= 8167);
}

static void TestSfpFormatCompliance(void) {
    PLAT_SFP_INFO info;
    char buf[128];

    memset(&info, 0, sizeof(info));
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "Unspecified") == 0);

    info.ExtSpecCode = 0x0Bu;
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strstr(buf, "0x0B") != NULL && strstr(buf, "100GBASE-CR4") != NULL);

    memset(&info, 0, sizeof(info));
    info.Compliance10G = 0x10u; // 10GBASE-SR
    info.Compliance1G = 0x01u;  // 1000BASE-SX
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "10GBASE-SR, 1000BASE-SX") == 0);

    memset(&info, 0, sizeof(info));
    info.CableTech = 0x04u; // Passive Copper
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "Passive Copper") == 0);

    // SFF-8636 Byte 131 40G compliance (bit 7 must NOT map to 10GBASE-ER)
    memset(&info, 0, sizeof(info));
    info.Identifier = PLAT_SFP_ID_QSFP_PLUS;
    info.IsQsfp = true;
    info.Compliance10G = 0x84u; // bit 7 extended flag + 40GBASE-SR4
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "40GBASE-SR4") == 0);

    info.Compliance10G = 0x08u;
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "40GBASE-CR4") == 0);

    info.Compliance10G = 0x02u;
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "40GBASE-LR4") == 0);

    info.Compliance10G = 0x01u;
    PlatSfpFormatCompliance(&info, buf, sizeof(buf));
    CHECK(strcmp(buf, "40G-Active-Cable") == 0);
}

static void TestEcAllowedAddr(void) {
    CHECK(PlatEcIsAllowedAddr(PLAT_EC_DEFAULT_ADDR));
    CHECK(PlatEcIsAllowedAddr(0x08u));
    CHECK(PlatEcIsAllowedAddr(0x2Fu));
    CHECK(PlatEcIsAllowedAddr(0x38u));
    CHECK(PlatEcIsAllowedAddr(0x77u));

    // Reject SMBus reserved low addresses 0x00..0x07
    for (uint16_t a = 0x00u; a <= 0x07u; a++) {
        CHECK(!PlatEcIsAllowedAddr(a));
    }
    // Reject EE1004 SPD write-protect / page addresses 0x30..0x37
    for (uint16_t a = 0x30u; a <= 0x37u; a++) {
        CHECK(!PlatEcIsAllowedAddr(a));
    }
    // Reject reserved high addresses 0x78..0x7F and out-of-range 10-bit/16-bit values
    for (uint16_t a = 0x78u; a <= 0x80u; a++) {
        CHECK(!PlatEcIsAllowedAddr(a));
    }
    CHECK(!PlatEcIsAllowedAddr(0x0138u));
    CHECK(!PlatEcIsAllowedAddr(0xFFFFu));
}

static void TestEcCrc8AndRealW510PecVectors(void) {
    // Empty / NULL update leaves CRC unchanged
    CHECK(PlatEcCrc8Update(0x00u, NULL, 4u) == 0x00u);
    CHECK(PlatEcCrc8Update(0x5Au, NULL, 0u) == 0x5Au);

    // 1. Live W510 EC 1.22 Version: TX 06 81 00 -> RX 00 05 31 2E 32 32 00 18
    const uint8_t txVer[] = { 0x06u, 0x81u, 0x00u };
    const uint8_t rxVer[] = { 0x00u, 0x05u, 0x31u, 0x2Eu, 0x32u, 0x32u, 0x00u, 0x18u };
    CHECK(PlatEcCalcPec(0x38u, txVer, sizeof(txVer), rxVer, 7u) == 0x18u);

    // 2. Live W510 MFG Mode: TX 03 BB 01 02 -> RX 00 01 00 0F
    const uint8_t txMfg[] = { 0x03u, 0xBBu, 0x01u, 0x02u };
    const uint8_t rxMfg[] = { 0x00u, 0x01u, 0x00u, 0x0Fu };
    CHECK(PlatEcCalcPec(0x38u, txMfg, sizeof(txMfg), rxMfg, 3u) == 0x0Fu);

    // 3. Live W510 AC Recovery Get (OS-locked): TX 03 BA 01 03 -> RX 40 01 EA AC
    const uint8_t txAc[] = { 0x03u, 0xBAu, 0x01u, 0x03u };
    const uint8_t rxAc[] = { 0x40u, 0x01u, 0xEAu, 0xACu };
    CHECK(PlatEcCalcPec(0x38u, txAc, sizeof(txAc), rxAc, 3u) == 0xACu);

    // 4. Live W510 Hang Status Get (OS-locked): TX 03 BD 01 00 -> RX 40 01 EA 19
    const uint8_t txHang[] = { 0x03u, 0xBDu, 0x01u, 0x00u };
    const uint8_t rxHang[] = { 0x40u, 0x01u, 0xEAu, 0x19u };
    CHECK(PlatEcCalcPec(0x38u, txHang, sizeof(txHang), rxHang, 3u) == 0x19u);

    // 5. Live W510 WDT Timeout Count Get (OS-locked): TX 03 55 03 04 00 00 -> RX 40 01 EA 19
    const uint8_t txWdt[] = { 0x03u, 0x55u, 0x03u, 0x04u, 0x00u, 0x00u };
    const uint8_t rxWdt[] = { 0x40u, 0x01u, 0xEAu, 0x19u };
    CHECK(PlatEcCalcPec(0x38u, txWdt, sizeof(txWdt), rxWdt, 3u) == 0x19u);

    // 6. Live W510 Fan Fault Source Get (OS-locked): TX 03 C1 00 -> RX 40 01 EA 7F
    const uint8_t txFan[] = { 0x03u, 0xC1u, 0x00u };
    const uint8_t rxFan[] = { 0x40u, 0x01u, 0xEAu, 0x7Fu };
    CHECK(PlatEcCalcPec(0x38u, txFan, sizeof(txFan), rxFan, 3u) == 0x7Fu);

    // 7. Live W510 zero-data error frame: TX 03 BE 01 55 -> RX 40 5D
    const uint8_t txZero[] = { 0x03u, 0xBEu, 0x01u, 0x55u };
    const uint8_t rxZero[] = { 0x40u, 0x5Du };
    CHECK(PlatEcCalcPec(0x38u, txZero, sizeof(txZero), rxZero, 1u) == 0x5Du);
}

static void TestEcBuildRequest(void) {
    uint8_t tx[PLAT_I2C_MAX_XFER_BYTES];
    size_t txLen = 0u;

    // Zero-payload command (Version 06/81)
    CHECK(PlatEcBuildRequest(PLAT_EC_TYPE_INFO, PLAT_EC_CMD_VERSION, NULL, 0u, tx, sizeof(tx), &txLen));
    CHECK(txLen == 3u);
    CHECK(tx[0] == 0x06u && tx[1] == 0x81u && tx[2] == 0x00u);

    // 1-byte payload (MFG Mode 03/BB/02)
    const uint8_t p1[] = { PLAT_EC_SUB_MFG_GET };
    CHECK(PlatEcBuildRequest(PLAT_EC_TYPE_SYS, PLAT_EC_CMD_MFG_MODE, p1, 1u, tx, sizeof(tx), &txLen));
    CHECK(txLen == 4u);
    CHECK(tx[0] == 0x03u && tx[1] == 0xBBu && tx[2] == 0x01u && tx[3] == 0x02u);

    // 3-byte payload (WDT Timeout Count 03/55/04 00 00)
    const uint8_t p3[] = { PLAT_EC_SUB_WDT_TIMEOUT_COUNT_GET, 0x00u, 0x00u };
    CHECK(PlatEcBuildRequest(PLAT_EC_TYPE_SYS, PLAT_EC_CMD_WDT_TIMEOUT_COUNT, p3, 3u, tx, sizeof(tx), &txLen));
    CHECK(txLen == 6u);
    CHECK(tx[0] == 0x03u && tx[1] == 0x55u && tx[2] == 0x03u &&
          tx[3] == 0x04u && tx[4] == 0x00u && tx[5] == 0x00u);

    // Max valid payload (PLAT_EC_MAX_TX_PAYLOAD = 61 -> total 64 == PLAT_I2C_MAX_XFER_BYTES)
    uint8_t maxPayload[PLAT_EC_MAX_TX_PAYLOAD];
    memset(maxPayload, 0xA5, sizeof(maxPayload));
    CHECK(PlatEcBuildRequest(0x03u, 0xC1u, maxPayload, (uint8_t)PLAT_EC_MAX_TX_PAYLOAD, tx, sizeof(tx), &txLen));
    CHECK(txLen == PLAT_I2C_MAX_XFER_BYTES);
    CHECK(tx[3] == 0xA5u && tx[PLAT_I2C_MAX_XFER_BYTES - 1u] == 0xA5u);

    // Invalid / overflow / NULL cases
    CHECK(!PlatEcBuildRequest(0x06u, 0x81u, NULL, 0u, NULL, sizeof(tx), &txLen));
    CHECK(!PlatEcBuildRequest(0x06u, 0x81u, NULL, 0u, tx, sizeof(tx), NULL));
    CHECK(!PlatEcBuildRequest(0x03u, 0xBBu, NULL, 1u, tx, sizeof(tx), &txLen));
    CHECK(!PlatEcBuildRequest(0x06u, 0x81u, NULL, 0u, tx, 2u, &txLen));
    CHECK(!PlatEcBuildRequest(0x03u, 0xBBu, p1, 1u, tx, 3u, &txLen));
    uint8_t bigBuf[PLAT_I2C_MAX_XFER_BYTES + 8u];
    uint8_t overPayload[PLAT_EC_MAX_TX_PAYLOAD + 1u];
    memset(overPayload, 0, sizeof(overPayload));
    CHECK(!PlatEcBuildRequest(0x03u, 0xC1u, overPayload, (uint8_t)(PLAT_EC_MAX_TX_PAYLOAD + 1u),
        bigBuf, sizeof(bigBuf), &txLen));
}

static void TestEcParseResponse(void) {
    PLAT_EC_RESPONSE resp;

    // 1. Live W510 Version (PLAT_EC_OK)
    const uint8_t txVer[] = { 0x06u, 0x81u, 0x00u };
    const uint8_t rxVer[] = { 0x00u, 0x05u, 0x31u, 0x2Eu, 0x32u, 0x32u, 0x00u, 0x18u };
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxVer, sizeof(rxVer), &resp) == PLAT_EC_OK);
    CHECK(resp.ErrFlag == 0x00u);
    CHECK(resp.DataLen == 5u);
    CHECK(resp.PecRead == 0x18u && resp.PecComputed == 0x18u);
    CHECK(memcmp(resp.Data, "1.22", 5u) == 0);

    // 2. Live W510 MFG Mode (PLAT_EC_OK)
    const uint8_t txMfg[] = { 0x03u, 0xBBu, 0x01u, 0x02u };
    const uint8_t rxMfg[] = { 0x00u, 0x01u, 0x00u, 0x0Fu };
    CHECK(PlatEcParseResponse(0x38u, txMfg, sizeof(txMfg), 1u, rxMfg, sizeof(rxMfg), &resp) == PLAT_EC_OK);
    CHECK(resp.ErrFlag == 0x00u && resp.DataLen == 1u && resp.Data[0] == 0x00u);

    // 3. Live W510 AC Recovery Get (PLAT_EC_OS_LOCKED, errFlag=0x40)
    const uint8_t txAc[] = { 0x03u, 0xBAu, 0x01u, 0x03u };
    const uint8_t rxAc[] = { 0x40u, 0x01u, 0xEAu, 0xACu };
    CHECK(PlatEcParseResponse(0x38u, txAc, sizeof(txAc), 1u, rxAc, sizeof(rxAc), &resp) == PLAT_EC_OS_LOCKED);
    CHECK(resp.ErrFlag == 0x40u && resp.DataLen == 1u && resp.Data[0] == 0xEAu && resp.PecRead == 0xACu);

    // 4. Live W510 Hang Status / WDT / Fan Fault (PLAT_EC_OS_LOCKED)
    const uint8_t txHang[] = { 0x03u, 0xBDu, 0x01u, 0x00u };
    const uint8_t rxHang[] = { 0x40u, 0x01u, 0xEAu, 0x19u };
    CHECK(PlatEcParseResponse(0x38u, txHang, sizeof(txHang), 1u, rxHang, sizeof(rxHang), &resp) == PLAT_EC_OS_LOCKED);

    const uint8_t txWdt[] = { 0x03u, 0x55u, 0x03u, 0x04u, 0x00u, 0x00u };
    const uint8_t rxWdt[] = { 0x40u, 0x01u, 0xEAu, 0x19u };
    CHECK(PlatEcParseResponse(0x38u, txWdt, sizeof(txWdt), 1u, rxWdt, sizeof(rxWdt), &resp) == PLAT_EC_OS_LOCKED);

    const uint8_t txFan[] = { 0x03u, 0xC1u, 0x00u };
    const uint8_t rxFan[] = { 0x40u, 0x01u, 0xEAu, 0x7Fu };
    CHECK(PlatEcParseResponse(0x38u, txFan, sizeof(txFan), 1u, rxFan, sizeof(rxFan), &resp) == PLAT_EC_OS_LOCKED);

    // 5. OS-locked with additional error bits (errFlag=0x62) + valid PEC -> PLAT_EC_OS_LOCKED
    uint8_t rxLock62[4] = { 0x62u, 0x01u, 0xEAu, 0x00u };
    rxLock62[3] = PlatEcCalcPec(0x38u, txFan, sizeof(txFan), rxLock62, 3u);
    CHECK(PlatEcParseResponse(0x38u, txFan, sizeof(txFan), 1u, rxLock62, sizeof(rxLock62), &resp) == PLAT_EC_OS_LOCKED);
    CHECK(resp.ErrFlag == 0x62u);

    // 6. Non-0x40 errFlag (e.g. 0x02) with valid PEC -> PLAT_EC_ERR_FLAG
    uint8_t rxErr[4] = { 0x02u, 0x01u, 0x00u, 0x00u };
    rxErr[3] = PlatEcCalcPec(0x38u, txFan, sizeof(txFan), rxErr, 3u);
    CHECK(PlatEcParseResponse(0x38u, txFan, sizeof(txFan), 1u, rxErr, sizeof(rxErr), &resp) == PLAT_EC_ERR_FLAG);
    CHECK(resp.ErrFlag == 0x02u && resp.PecRead == resp.PecComputed);

    // 7. Zero-data response (expectedDataLen == 0): 03 BE 01 55 -> 40 5D
    const uint8_t txZero[] = { 0x03u, 0xBEu, 0x01u, 0x55u };
    const uint8_t rxZero[] = { 0x40u, 0x5Du };
    CHECK(PlatEcParseResponse(0x38u, txZero, sizeof(txZero), 0u, rxZero, sizeof(rxZero), &resp) == PLAT_EC_OS_LOCKED);
    CHECK(resp.ErrFlag == 0x40u && resp.DataLen == 0u && resp.PecRead == 0x5Du);

    // Zero-data OK response
    uint8_t rxZeroOk[2] = { 0x00u, 0x00u };
    rxZeroOk[1] = PlatEcCalcPec(0x38u, txZero, sizeof(txZero), rxZeroOk, 1u);
    CHECK(PlatEcParseResponse(0x38u, txZero, sizeof(txZero), 0u, rxZeroOk, sizeof(rxZeroOk), &resp) == PLAT_EC_OK);

    // 8. PEC MUST be validated BEFORE errFlag: flipped bit with errFlag==0x40 -> PLAT_EC_BAD_PEC
    uint8_t rxBadPecLock[4];
    memcpy(rxBadPecLock, rxAc, sizeof(rxAc));
    rxBadPecLock[3] ^= 0x01u;
    CHECK(PlatEcParseResponse(0x38u, txAc, sizeof(txAc), 1u, rxBadPecLock, sizeof(rxBadPecLock), &resp) == PLAT_EC_BAD_PEC);
    CHECK(resp.PecRead != resp.PecComputed);

    // Flipped bit in version payload -> PLAT_EC_BAD_PEC
    uint8_t rxBadVer[8];
    memcpy(rxBadVer, rxVer, sizeof(rxVer));
    rxBadVer[4] ^= 0x04u;
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxBadVer, sizeof(rxBadVer), &resp) == PLAT_EC_BAD_PEC);

    // Zero-data bad PEC
    const uint8_t rxZeroBad[] = { 0x40u, 0x5Cu };
    CHECK(PlatEcParseResponse(0x38u, txZero, sizeof(txZero), 0u, rxZeroBad, sizeof(rxZeroBad), &resp) == PLAT_EC_BAD_PEC);

    // 9. Bad lengths: actualLen > expectedDataLen, truncated rx buffer, short zero-data buffer
    const uint8_t rxTooLong[] = { 0x00u, 0x06u, 0x31u, 0x2Eu, 0x32u, 0x32u, 0x00u, 0x00u, 0x00u };
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxTooLong, sizeof(rxTooLong), &resp) == PLAT_EC_BAD_LEN);

    // actualLen == 5, expectedDataLen == 5, but rxLen == 7 (missing PEC byte at index 7)
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxVer, 7u, &resp) == PLAT_EC_BAD_LEN);
    // rxLen < 3 when expectedDataLen > 0
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxVer, 2u, &resp) == PLAT_EC_BAD_LEN);
    // rxLen < 2 when expectedDataLen == 0
    CHECK(PlatEcParseResponse(0x38u, txZero, sizeof(txZero), 0u, rxZero, 1u, &resp) == PLAT_EC_BAD_LEN);

    // Shorter actualLen than expectedDataLen (e.g. EC returns 4 bytes when 5 expected) with valid PEC
    uint8_t rxShortVer[8] = { 0x00u, 0x04u, '1', '.', '2', '2', 0x00u, 0x00u };
    rxShortVer[6] = PlatEcCalcPec(0x38u, txVer, sizeof(txVer), rxShortVer, 6u);
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxShortVer, sizeof(rxShortVer), &resp) == PLAT_EC_OK);
    CHECK(resp.DataLen == 4u && memcmp(resp.Data, "1.22", 4u) == 0);

    // 10. Bad parameters: NULL pointers, invalid addr7, short/oversized txLen, oversized expectedDataLen
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxVer, sizeof(rxVer), NULL) == PLAT_EC_BAD_PARAM);
    CHECK(PlatEcParseResponse(0x38u, NULL, sizeof(txVer), 5u, rxVer, sizeof(rxVer), &resp) == PLAT_EC_BAD_PARAM);
    CHECK(PlatEcParseResponse(0x38u, txVer, 2u, 5u, rxVer, sizeof(rxVer), &resp) == PLAT_EC_BAD_PARAM);
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, NULL, sizeof(rxVer), &resp) == PLAT_EC_BAD_PARAM);
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), 5u, rxVer, 0u, &resp) == PLAT_EC_BAD_PARAM);
    CHECK(PlatEcParseResponse(0x80u, txVer, sizeof(txVer), 5u, rxVer, sizeof(rxVer), &resp) == PLAT_EC_BAD_PARAM);
    CHECK(PlatEcParseResponse(0x38u, txVer, sizeof(txVer), (uint8_t)(PLAT_EC_MAX_RX_DATA + 1u),
        rxVer, sizeof(rxVer), &resp) == PLAT_EC_BAD_PARAM);
}

static void TestEcDecodeVersion(void) {
    char ver[16];

    // Real W510 EC 1.22 ("1.22\0")
    const uint8_t v122[] = { 0x31u, 0x2Eu, 0x32u, 0x32u, 0x00u };
    CHECK(PlatEcDecodeVersion(v122, sizeof(v122), ver, sizeof(ver)));
    CHECK(strcmp(ver, "1.22") == 0);

    // 4-byte non-NUL-terminated ("1.05")
    const uint8_t v105[] = { '1', '.', '0', '5' };
    CHECK(PlatEcDecodeVersion(v105, sizeof(v105), ver, sizeof(ver)));
    CHECK(strcmp(ver, "1.05") == 0);

    // 5-byte non-NUL-terminated ("1.22A")
    const uint8_t v5[] = { '1', '.', '2', '2', 'A' };
    CHECK(PlatEcDecodeVersion(v5, sizeof(v5), ver, sizeof(ver)));
    CHECK(strcmp(ver, "1.22A") == 0);

    // NUL terminates early even if trailing bytes exist
    const uint8_t vEarlyNul[] = { '2', '.', '0', '\0', 0xFFu };
    CHECK(PlatEcDecodeVersion(vEarlyNul, sizeof(vEarlyNul), ver, sizeof(ver)));
    CHECK(strcmp(ver, "2.0") == 0);

    // Reject empty, all-zero, all-0xFF, 0xEA, non-printable, whitespace-only, NULL, small cap
    const uint8_t zeros[] = { 0x00u, 0x00u, 0x00u, 0x00u, 0x00u };
    const uint8_t ffs[] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu };
    const uint8_t eas[] = { 0xEAu };
    const uint8_t ctrl[] = { '1', '.', 0x07u, '2', '\0' };
    const uint8_t spaces[] = { ' ', ' ', ' ', '\0' };
    CHECK(!PlatEcDecodeVersion(NULL, 5u, ver, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(v122, 0u, ver, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(v122, sizeof(v122), NULL, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(v122, sizeof(v122), ver, 0u));
    CHECK(!PlatEcDecodeVersion(v122, sizeof(v122), ver, 1u));
    CHECK(!PlatEcDecodeVersion(v122, sizeof(v122), ver, 4u)); // needs 5 bytes for "1.22\0"
    CHECK(!PlatEcDecodeVersion(zeros, sizeof(zeros), ver, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(ffs, sizeof(ffs), ver, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(eas, sizeof(eas), ver, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(ctrl, sizeof(ctrl), ver, sizeof(ver)));
    CHECK(!PlatEcDecodeVersion(spaces, sizeof(spaces), ver, sizeof(ver)));
}

static void TestEcAcRecoveryName(void) {
    CHECK(strcmp(PlatEcAcRecoveryName(0u), "Power On") == 0);
    CHECK(strcmp(PlatEcAcRecoveryName(1u), "Last State") == 0);
    CHECK(strcmp(PlatEcAcRecoveryName(2u), "Power Off") == 0);
    CHECK(strcmp(PlatEcAcRecoveryName(3u), "Unknown") == 0);
    CHECK(strcmp(PlatEcAcRecoveryName(0xEAu), "Unknown") == 0);
    CHECK(strcmp(PlatEcAcRecoveryName(0xFFu), "Unknown") == 0);
}

int main(void) {
    printf("Running platctl offline unit tests...\n");
    RUN_TEST(TestAbiConstantsAndLayout);
    RUN_TEST(TestParseDateTimeArgsValid);
    RUN_TEST(TestParseDateTimeArgsInvalid);
    RUN_TEST(TestParseU32);
    RUN_TEST(TestParseHexByte);
    RUN_TEST(TestCrc32Update);
    RUN_TEST(TestFormatMilliValue);
    RUN_TEST(TestCopyFixedAscii);
    RUN_TEST(TestI2cAndSpiAbiStructs);
    RUN_TEST(TestPlatParseI2cRangeValid);
    RUN_TEST(TestPlatParseI2cRangeInvalid);
    RUN_TEST(TestPlatI2cBitmap);
    RUN_TEST(TestPlatSpiJedecVendorName);
    RUN_TEST(TestPlatSpiBufferIsAllByte);
    RUN_TEST(TestPlatParseCsRangeValid);
    RUN_TEST(TestPlatParseCsRangeInvalid);
    RUN_TEST(TestSpdCrc16);
    RUN_TEST(TestSpdLooksValidFilter);
    RUN_TEST(TestSpdParseDdr4RealD920S10);
    RUN_TEST(TestSpdParseDdr4Variants);
    RUN_TEST(TestSpdParseDdr3);
    RUN_TEST(TestSpdJep106Lookup);
    RUN_TEST(TestSpdAndSfpAllowedAddrs);
    RUN_TEST(TestSfpLooksValidFilter);
    RUN_TEST(TestSfpParseRealD920S10LuxshareDac);
    RUN_TEST(TestSfpParseOpticalWithDdm);
    RUN_TEST(TestSfpParseSff8636Qsfp28);
    RUN_TEST(TestSfpTenthUwToMilliDbm);
    RUN_TEST(TestSfpFormatCompliance);
    RUN_TEST(TestEcAllowedAddr);
    RUN_TEST(TestEcCrc8AndRealW510PecVectors);
    RUN_TEST(TestEcBuildRequest);
    RUN_TEST(TestEcParseResponse);
    RUN_TEST(TestEcDecodeVersion);
    RUN_TEST(TestEcAcRecoveryName);

    printf("Summary: %d run, %d failed\n", g_testsRun, g_testsFailed);
    return (g_testsFailed == 0) ? 0 : 1;
}
