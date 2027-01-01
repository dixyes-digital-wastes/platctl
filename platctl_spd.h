// SPDX-License-Identifier: MIT
#pragma once

// Pure-C JEDEC DDR4 (EE1004 512 B) / DDR3 (256 B) SPD validator and decoder.
// Shared between platctl.c and the offline unit test suite.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PLAT_SPD_DRAM_DDR3          0x0Bu
#define PLAT_SPD_DRAM_DDR4          0x0Cu

#define PLAT_SPD_DDR3_SIZE          256u
#define PLAT_SPD_DDR4_SIZE          512u

#define PLAT_SPD_ADDR_MIN           0x50u
#define PLAT_SPD_ADDR_MAX           0x57u

// EE1004 SPD page-select I2C addresses (NEVER write to 0x30..0x35 SWP/CWP/RPS!)
#define PLAT_SPD_EE1004_SPA0        0x36u
#define PLAT_SPD_EE1004_SPA1        0x37u

typedef struct _PLAT_SPD_INFO {
    uint8_t  DramType;           // 0x0B = DDR3, 0x0C = DDR4
    uint8_t  SpdRevMajor;
    uint8_t  SpdRevMinor;
    uint8_t  ModuleTypeCode;     // Byte 3 bits[3:0]
    uint32_t DieDensityMb;       // Per-die density in Mbit
    uint32_t PrimaryBusWidth;    // 8/16/32/64 bits
    uint32_t EccBits;            // 0 or 8 bits
    uint32_t DeviceWidth;        // 4/8/16/32 bits (x4/x8/x16)
    uint32_t Ranks;              // 1..8
    uint32_t DieCount;           // 1 (monolithic) or 2..8 (3DS)
    uint32_t TotalCapacityMiB;   // Total DIMM capacity in MiB
    uint32_t DataRateMTs;        // Effective data rate in MT/s (e.g. 2666)
    int32_t  TCkMinPs;
    int32_t  TAaMinPs;
    int32_t  TRcdMinPs;
    int32_t  TRpMinPs;
    int32_t  TRasMinPs;
    uint32_t ClCycles;
    uint32_t TRcdCycles;
    uint32_t TRpCycles;
    uint32_t TRasCycles;
    uint32_t VoltageMilliV;      // 1200 (DDR4), 1500/1350/1250 (DDR3)
    bool     HasEcc;
    bool     HasThermalSensor;
    bool     Block0CrcOk;
    uint16_t Block0CrcStored;
    uint16_t Block0CrcComputed;
    bool     HasBlock1Crc;
    bool     Block1CrcOk;
    uint16_t Block1CrcStored;
    uint16_t Block1CrcComputed;
    bool     HasPage1;           // True when manufacturing section is decoded
    uint8_t  ModuleMfrBank;      // JEP106 continuation count (0-based)
    uint8_t  ModuleMfrId;        // JEP106 manufacturer ID (with parity bit)
    uint8_t  DramMfrBank;
    uint8_t  DramMfrId;
    bool     HasMfgDate;
    uint16_t MfgYear;
    uint8_t  MfgWeek;
    uint8_t  SerialBytes[4];
    char     SerialNumber[9];    // 8 uppercase hex chars + NUL
    char     PartNumber[21];     // Up to 20 trimmed ASCII chars + NUL
} PLAT_SPD_INFO;

// JEDEC SPD CRC-16/XMODEM (poly 0x1021, init 0x0000, MSB-first, no final XOR)
static inline uint16_t PlatSpdCrc16(const uint8_t *buf, size_t len) {
    if (buf == NULL || len == 0u) {
        return 0u;
    }
    uint16_t crc = 0u;
    for (size_t i = 0u; i < len; i++) {
        crc = (uint16_t)(crc ^ (uint16_t)((uint32_t)buf[i] << 8));
        for (int bit = 0; bit < 8; bit++) {
            if ((crc & 0x8000u) != 0u) {
                crc = (uint16_t)(((uint32_t)crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)((uint32_t)crc << 1);
            }
        }
    }
    return crc;
}

static inline uint16_t PlatSpdReadLe16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static inline bool PlatSpdBcdToU8(uint8_t bcd, uint8_t *outVal) {
    if (outVal == NULL) {
        return false;
    }
    uint8_t hi = (uint8_t)((bcd >> 4) & 0x0Fu);
    uint8_t lo = (uint8_t)(bcd & 0x0Fu);
    if (hi > 9u || lo > 9u) {
        return false;
    }
    *outVal = (uint8_t)(hi * 10u + lo);
    return true;
}

static inline void PlatSpdCopyTrimmedAscii(
    char *dst,
    size_t dstSize,
    const uint8_t *src,
    size_t srcLen
) {
    if (dst == NULL || dstSize == 0u) {
        return;
    }
    if (src == NULL || srcLen == 0u) {
        dst[0] = '\0';
        return;
    }
    size_t end = srcLen;
    while (end > 0u && (src[end - 1u] == 0x20u || src[end - 1u] == 0x00u)) {
        end--;
    }
    size_t limit = (end < (dstSize - 1u)) ? end : (dstSize - 1u);
    for (size_t i = 0u; i < limit; i++) {
        uint8_t ch = src[i];
        dst[i] = (ch >= 0x20u && ch <= 0x7Eu) ? (char)ch : '?';
    }
    dst[limit] = '\0';
}

static inline bool PlatSpdIsAllowedAddr(uint16_t addr) {
    return (addr >= PLAT_SPD_ADDR_MIN && addr <= PLAT_SPD_ADDR_MAX);
}

static inline const char *PlatSpdDramTypeName(uint8_t dramType) {
    switch (dramType) {
    case PLAT_SPD_DRAM_DDR3: return "DDR3";
    case PLAT_SPD_DRAM_DDR4: return "DDR4";
    default:                 return "Unknown";
    }
}

static inline bool PlatSpdIsValidModuleType(uint8_t dramType, uint8_t moduleTypeCode) {
    uint8_t mt = (uint8_t)(moduleTypeCode & 0x0Fu);
    if (dramType == PLAT_SPD_DRAM_DDR4) {
        switch (mt) {
        case 0x01u: // RDIMM
        case 0x02u: // UDIMM
        case 0x03u: // SO-DIMM
        case 0x04u: // LRDIMM
        case 0x05u: // Mini-RDIMM
        case 0x06u: // Mini-UDIMM
        case 0x08u: // 72b-SO-RDIMM
        case 0x09u: // 72b-SO-UDIMM
        case 0x0Cu: // 16b-SO-DIMM
        case 0x0Du: // 32b-SO-DIMM
        case 0x0Eu: // Non-DIMM (Solder-Down)
            return true;
        default:
            return false;
        }
    }
    if (dramType == PLAT_SPD_DRAM_DDR3) {
        switch (mt) {
        case 0x01u: // RDIMM
        case 0x02u: // UDIMM
        case 0x03u: // SO-DIMM
        case 0x04u: // Micro-DIMM
        case 0x05u: // Mini-RDIMM
        case 0x06u: // Mini-UDIMM
        case 0x08u: // 72b-SO-RDIMM
        case 0x09u: // 72b-SO-UDIMM
        case 0x0Bu: // LRDIMM
        case 0x0Cu: // 16b-SO-DIMM
        case 0x0Du: // 32b-SO-DIMM
            return true;
        default:
            return false;
        }
    }
    return false;
}

static inline const char *PlatSpdModuleTypeName(uint8_t dramType, uint8_t rawByte3) {
    uint8_t mt = (uint8_t)(rawByte3 & 0x0Fu);
    if (dramType == PLAT_SPD_DRAM_DDR4) {
        switch (mt) {
        case 0x01u: return "RDIMM";
        case 0x02u: return "UDIMM";
        case 0x03u: return "SO-DIMM";
        case 0x04u: return "LRDIMM";
        case 0x05u: return "Mini-RDIMM";
        case 0x06u: return "Mini-UDIMM";
        case 0x08u: return "72b-SO-RDIMM";
        case 0x09u: return "72b-SO-UDIMM";
        case 0x0Cu: return "16b-SO-DIMM";
        case 0x0Du: return "32b-SO-DIMM";
        case 0x0Eu: return "Solder-Down";
        default:    return "Unknown";
        }
    }
    if (dramType == PLAT_SPD_DRAM_DDR3) {
        switch (mt) {
        case 0x01u: return "RDIMM";
        case 0x02u: return "UDIMM";
        case 0x03u: return "SO-DIMM";
        case 0x04u: return "Micro-DIMM";
        case 0x05u: return "Mini-RDIMM";
        case 0x06u: return "Mini-UDIMM";
        case 0x08u: return "72b-SO-UDIMM";
        case 0x09u: return "72b-SO-RDIMM";
        case 0x0Bu: return "LRDIMM";
        case 0x0Cu: return "16b-SO-DIMM";
        case 0x0Du: return "32b-SO-DIMM";
        default:    return "Unknown";
        }
    }
    return "Unknown";
}

// JEP106 manufacturer lookup: bank = continuation count (0-based, raw[lsb] & 0x7F),
// mfrId = manufacturer byte (bit 7 odd parity is masked off for matching).
static inline const char *PlatSpdJep106Name(uint8_t bank, uint8_t mfrId) {
    uint8_t id7 = (uint8_t)(mfrId & 0x7Fu);
    switch (bank) {
    case 0u:
        switch (id7) {
        case 0x04u: return "Fujitsu";
        case 0x09u: return "Intel";
        case 0x10u: return "NEC";
        case 0x18u: return "Toshiba/Kioxia";
        case 0x2Cu: return "Micron";
        case 0x2Du: return "SK Hynix";
        case 0x41u: return "Infineon";
        case 0x4Eu: return "Samsung";
        default:    break;
        }
        break;
    case 1u:
        switch (id7) {
        case 0x14u: return "Smart Modular";
        case 0x18u: return "Kingston";
        case 0x40u: return "Viking";
        case 0x4Fu: return "Transcend";
        case 0x7Au: return "Apacer";
        default:    break;
        }
        break;
    case 2u:
        switch (id7) {
        case 0x1Eu: return "Corsair";
        case 0x7Eu: return "Elpida";
        default:    break;
        }
        break;
    case 3u:
        switch (id7) {
        case 0x0Bu: return "Nanya";
        case 0x25u: return "Kingmax";
        default:    break;
        }
        break;
    case 4u:
        switch (id7) {
        case 0x23u: return "Renesas";
        case 0x43u: return "Ramaxel";
        case 0x4Bu: return "ADATA";
        case 0x4Du: return "G.Skill";
        case 0x6Fu: return "Team Group";
        default:    break;
        }
        break;
    case 5u:
        switch (id7) {
        case 0x02u: return "Patriot";
        case 0x1Bu: return "Crucial";
        default:    break;
        }
        break;
    case 6u:
        switch (id7) {
        case 0x71u: return "Innodisk";
        default:    break;
        }
        break;
    case 10u:
        switch (id7) {
        case 0x11u: return "CXMT";
        default:    break;
        }
        break;
    default:
        break;
    }
    return "Unknown";
}

static inline uint32_t PlatSpdDataRateFromTckPs(int32_t tCkMinPs) {
    if (tCkMinPs <= 0) {
        return 0u;
    }
    // Snap standard JEDEC DDR3/DDR4 tCKmin bins to canonical MT/s labels
    if (tCkMinPs == 2500) {
        return 800u;
    }
    if (tCkMinPs == 1875) {
        return 1066u;
    }
    if (tCkMinPs == 1500) {
        return 1333u;
    }
    if (tCkMinPs == 1250) {
        return 1600u;
    }
    if (tCkMinPs == 1071 || tCkMinPs == 1072) {
        return 1866u;
    }
    if (tCkMinPs == 937 || tCkMinPs == 938) {
        return 2133u;
    }
    if (tCkMinPs == 833 || tCkMinPs == 834) {
        return 2400u;
    }
    if (tCkMinPs == 750) {
        return 2666u;
    }
    if (tCkMinPs == 681 || tCkMinPs == 682) {
        return 2933u;
    }
    if (tCkMinPs == 625) {
        return 3200u;
    }
    if (tCkMinPs == 555 || tCkMinPs == 556) {
        return 3600u;
    }
    return (uint32_t)((2000000 + tCkMinPs / 2) / tCkMinPs);
}

// JEDEC JESD21-C Annex L cycle rounding rule: floor((t / tCK) + 0.974)
static inline uint32_t PlatSpdPsToCycles(int32_t timePs, int32_t tCkMinPs) {
    if (timePs <= 0 || tCkMinPs <= 0) {
        return 0u;
    }
    int64_t num = (int64_t)timePs * 1000 + 974 * (int64_t)tCkMinPs;
    int64_t den = 1000 * (int64_t)tCkMinPs;
    if (num <= 0 || den <= 0) {
        return 0u;
    }
    return (uint32_t)(num / den);
}

static inline bool PlatSpdLooksValid(const uint8_t *page0, size_t len) {
    if (page0 == NULL || len < 128u) {
        return false;
    }

    uint8_t dramType = page0[2];
    if (dramType == PLAT_SPD_DRAM_DDR4) {
        uint8_t bytesUsed = (uint8_t)(page0[0] & 0x0Fu);
        uint8_t bytesTotal = (uint8_t)((page0[0] >> 4) & 0x07u);
        uint8_t densityCode = (uint8_t)(page0[4] & 0x0Fu);
        if (bytesUsed < 1u || bytesUsed > 4u || bytesTotal < 1u || bytesTotal > 2u) {
            return false;
        }
        if (!PlatSpdIsValidModuleType(dramType, page0[3])) {
            return false;
        }
        if (densityCode > 9u || page0[18] == 0u) {
            return false;
        }
        uint16_t computed = PlatSpdCrc16(page0, 126u);
        uint16_t stored = PlatSpdReadLe16(&page0[126]);
        return (computed == stored);
    }

    if (dramType == PLAT_SPD_DRAM_DDR3) {
        uint8_t densityCode = (uint8_t)(page0[4] & 0x0Fu);
        if (!PlatSpdIsValidModuleType(dramType, page0[3])) {
            return false;
        }
        if (densityCode > 6u || page0[10] == 0u || page0[11] == 0u || page0[12] == 0u) {
            return false;
        }
        size_t crcLen = ((page0[0] & 0x80u) != 0u) ? 117u : 126u;
        uint16_t computed = PlatSpdCrc16(page0, crcLen);
        uint16_t stored = PlatSpdReadLe16(&page0[126]);
        return (computed == stored);
    }

    return false;
}

static inline bool PlatSpdParseDdr4(
    const uint8_t *raw,
    size_t len,
    PLAT_SPD_INFO *out
) {
    if (raw == NULL || out == NULL || len < 128u) {
        return false;
    }
    uint8_t densityCode = (uint8_t)(raw[4] & 0x0Fu);
    uint32_t dieDensityMb = 0u;
    if (densityCode <= 7u) {
        dieDensityMb = 256u << densityCode;
    } else if (densityCode == 8u) {
        dieDensityMb = 12288u;
    } else if (densityCode == 9u) {
        dieDensityMb = 24576u;
    } else {
        return false;
    }

    uint8_t busCode = (uint8_t)(raw[13] & 0x07u);
    uint8_t devCode = (uint8_t)(raw[12] & 0x07u);
    if (busCode > 3u || devCode > 3u) {
        return false;
    }

    uint32_t primaryBusWidth = 8u << busCode;
    uint32_t deviceWidth = 4u << devCode;
    if (deviceWidth == 0u || deviceWidth > primaryBusWidth) {
        return false;
    }

    uint32_t ranks = (uint32_t)((raw[12] >> 3) & 0x07u) + 1u;
    uint32_t dieCount = 1u;
    if ((raw[6] & 0x03u) == 0x02u) {
        dieCount = (uint32_t)((raw[6] >> 4) & 0x07u) + 1u;
    }

    int32_t tCkMinPs = (int32_t)raw[18] * 125 + (int32_t)(int8_t)raw[125];
    if (tCkMinPs <= 0) {
        return false;
    }

    int32_t tAaMinPs = (int32_t)raw[24] * 125 + (int32_t)(int8_t)raw[123];
    int32_t tRcdMinPs = (int32_t)raw[25] * 125 + (int32_t)(int8_t)raw[122];
    int32_t tRpMinPs = (int32_t)raw[26] * 125 + (int32_t)(int8_t)raw[121];
    uint32_t tRasMtb = (((uint32_t)(raw[27] & 0x0Fu)) << 8) | (uint32_t)raw[28];
    int32_t tRasMinPs = (int32_t)(tRasMtb * 125u);

    out->DramType = PLAT_SPD_DRAM_DDR4;
    out->SpdRevMajor = (uint8_t)((raw[1] >> 4) & 0x0Fu);
    out->SpdRevMinor = (uint8_t)(raw[1] & 0x0Fu);
    out->ModuleTypeCode = (uint8_t)(raw[3] & 0x0Fu);
    out->DieDensityMb = dieDensityMb;
    out->PrimaryBusWidth = primaryBusWidth;
    out->HasEcc = (((raw[13] >> 3) & 0x03u) != 0u);
    out->EccBits = out->HasEcc ? 8u : 0u;
    out->DeviceWidth = deviceWidth;
    out->Ranks = ranks;
    out->DieCount = dieCount;
    out->TotalCapacityMiB = (dieDensityMb / 8u) * (primaryBusWidth / deviceWidth) * ranks * dieCount;
    out->TCkMinPs = tCkMinPs;
    out->DataRateMTs = PlatSpdDataRateFromTckPs(tCkMinPs);
    out->TAaMinPs = tAaMinPs;
    out->TRcdMinPs = tRcdMinPs;
    out->TRpMinPs = tRpMinPs;
    out->TRasMinPs = tRasMinPs;
    out->ClCycles = PlatSpdPsToCycles(tAaMinPs, tCkMinPs);
    out->TRcdCycles = PlatSpdPsToCycles(tRcdMinPs, tCkMinPs);
    out->TRpCycles = PlatSpdPsToCycles(tRpMinPs, tCkMinPs);
    out->TRasCycles = PlatSpdPsToCycles(tRasMinPs, tCkMinPs);
    out->VoltageMilliV = ((raw[11] & 0x01u) != 0u) ? 1200u : 0u;
    out->HasThermalSensor = ((raw[14] & 0x80u) != 0u);

    out->Block0CrcComputed = PlatSpdCrc16(raw, 126u);
    out->Block0CrcStored = PlatSpdReadLe16(&raw[126]);
    out->Block0CrcOk = (out->Block0CrcComputed == out->Block0CrcStored);

    if (len >= 256u && ((raw[0] & 0x0Fu) >= 2u)) {
        out->HasBlock1Crc = true;
        out->Block1CrcComputed = PlatSpdCrc16(&raw[128], 126u);
        out->Block1CrcStored = PlatSpdReadLe16(&raw[254]);
        out->Block1CrcOk = (out->Block1CrcComputed == out->Block1CrcStored);
    }

    if (len >= 384u) {
        out->HasPage1 = true;
        out->ModuleMfrBank = (uint8_t)(raw[320] & 0x7Fu);
        out->ModuleMfrId = raw[321];
        out->DramMfrBank = (uint8_t)(raw[350] & 0x7Fu);
        out->DramMfrId = raw[351];

        uint8_t yr = 0u;
        uint8_t wk = 0u;
        if (PlatSpdBcdToU8(raw[323], &yr) &&
            PlatSpdBcdToU8(raw[324], &wk) &&
            wk >= 1u && wk <= 53u) {
            out->HasMfgDate = true;
            out->MfgYear = (uint16_t)(2000u + (uint16_t)yr);
            out->MfgWeek = wk;
        }

        memcpy(out->SerialBytes, &raw[325], 4u);
        snprintf(out->SerialNumber, sizeof(out->SerialNumber),
            "%02X%02X%02X%02X",
            (unsigned int)raw[325], (unsigned int)raw[326],
            (unsigned int)raw[327], (unsigned int)raw[328]);
        PlatSpdCopyTrimmedAscii(out->PartNumber, sizeof(out->PartNumber), &raw[329], 20u);
    }

    return true;
}

static inline bool PlatSpdParseDdr3(
    const uint8_t *raw,
    size_t len,
    PLAT_SPD_INFO *out
) {
    if (raw == NULL || out == NULL || len < 128u) {
        return false;
    }
    uint8_t densityCode = (uint8_t)(raw[4] & 0x0Fu);
    if (densityCode > 6u) {
        return false;
    }
    uint32_t dieDensityMb = 256u << densityCode;

    uint8_t busCode = (uint8_t)(raw[8] & 0x07u);
    uint8_t devCode = (uint8_t)(raw[7] & 0x07u);
    if (busCode > 3u || devCode > 3u) {
        return false;
    }

    uint32_t primaryBusWidth = 8u << busCode;
    uint32_t deviceWidth = 4u << devCode;
    if (deviceWidth == 0u || deviceWidth > primaryBusWidth) {
        return false;
    }
    uint32_t ranks = (uint32_t)((raw[7] >> 3) & 0x07u) + 1u;

    int32_t mtbNum = (int32_t)raw[10];
    int32_t mtbDen = (int32_t)raw[11];
    if (mtbNum <= 0 || mtbDen <= 0) {
        return false;
    }
    int32_t ftbNum = (int32_t)((raw[9] >> 4) & 0x0Fu);
    int32_t ftbDen = (int32_t)(raw[9] & 0x0Fu);

    int32_t tCkFtb = (ftbDen > 0) ? (((int32_t)(int8_t)raw[34] * ftbNum) / ftbDen) : 0;
    int32_t tAaFtb = (ftbDen > 0) ? (((int32_t)(int8_t)raw[35] * ftbNum) / ftbDen) : 0;
    int32_t tRcdFtb = (ftbDen > 0) ? (((int32_t)(int8_t)raw[36] * ftbNum) / ftbDen) : 0;
    int32_t tRpFtb = (ftbDen > 0) ? (((int32_t)(int8_t)raw[37] * ftbNum) / ftbDen) : 0;

    int32_t tCkMinPs = ((int32_t)raw[12] * 1000 * mtbNum) / mtbDen + tCkFtb;
    if (tCkMinPs <= 0) {
        return false;
    }
    int32_t tAaMinPs = ((int32_t)raw[16] * 1000 * mtbNum) / mtbDen + tAaFtb;
    int32_t tRcdMinPs = ((int32_t)raw[18] * 1000 * mtbNum) / mtbDen + tRcdFtb;
    int32_t tRpMinPs = ((int32_t)raw[20] * 1000 * mtbNum) / mtbDen + tRpFtb;
    uint32_t tRasMtb = (((uint32_t)(raw[21] & 0x0Fu)) << 8) | (uint32_t)raw[22];
    int32_t tRasMinPs = (int32_t)(((int64_t)tRasMtb * 1000 * (int64_t)mtbNum) / (int64_t)mtbDen);

    out->DramType = PLAT_SPD_DRAM_DDR3;
    out->SpdRevMajor = (uint8_t)((raw[1] >> 4) & 0x0Fu);
    out->SpdRevMinor = (uint8_t)(raw[1] & 0x0Fu);
    out->ModuleTypeCode = (uint8_t)(raw[3] & 0x0Fu);
    out->DieDensityMb = dieDensityMb;
    out->PrimaryBusWidth = primaryBusWidth;
    out->HasEcc = (((raw[8] >> 3) & 0x03u) != 0u);
    out->EccBits = out->HasEcc ? 8u : 0u;
    out->DeviceWidth = deviceWidth;
    out->Ranks = ranks;
    out->DieCount = 1u;
    out->TotalCapacityMiB = (dieDensityMb / 8u) * (primaryBusWidth / deviceWidth) * ranks;
    out->TCkMinPs = tCkMinPs;
    out->DataRateMTs = PlatSpdDataRateFromTckPs(tCkMinPs);
    out->TAaMinPs = tAaMinPs;
    out->TRcdMinPs = tRcdMinPs;
    out->TRpMinPs = tRpMinPs;
    out->TRasMinPs = tRasMinPs;
    out->ClCycles = PlatSpdPsToCycles(tAaMinPs, tCkMinPs);
    out->TRcdCycles = PlatSpdPsToCycles(tRcdMinPs, tCkMinPs);
    out->TRpCycles = PlatSpdPsToCycles(tRpMinPs, tCkMinPs);
    out->TRasCycles = PlatSpdPsToCycles(tRasMinPs, tCkMinPs);

    if ((raw[6] & 0x04u) != 0u) {
        out->VoltageMilliV = 1250u;
    } else if ((raw[6] & 0x02u) != 0u) {
        out->VoltageMilliV = 1350u;
    } else if ((raw[6] & 0x01u) == 0u) {
        out->VoltageMilliV = 1500u;
    }
    out->HasThermalSensor = ((raw[32] & 0x80u) != 0u);

    size_t crcLen = ((raw[0] & 0x80u) != 0u) ? 117u : 126u;
    out->Block0CrcComputed = PlatSpdCrc16(raw, crcLen);
    out->Block0CrcStored = PlatSpdReadLe16(&raw[126]);
    out->Block0CrcOk = (out->Block0CrcComputed == out->Block0CrcStored);

    out->ModuleMfrBank = (uint8_t)(raw[117] & 0x7Fu);
    out->ModuleMfrId = raw[118];

    uint8_t yr = 0u;
    uint8_t wk = 0u;
    if (PlatSpdBcdToU8(raw[120], &yr) &&
        PlatSpdBcdToU8(raw[121], &wk) &&
        wk >= 1u && wk <= 53u) {
        out->HasMfgDate = true;
        out->MfgYear = (uint16_t)(2000u + (uint16_t)yr);
        out->MfgWeek = wk;
    }

    memcpy(out->SerialBytes, &raw[122], 4u);
    snprintf(out->SerialNumber, sizeof(out->SerialNumber),
        "%02X%02X%02X%02X",
        (unsigned int)raw[122], (unsigned int)raw[123],
        (unsigned int)raw[124], (unsigned int)raw[125]);

    if (len >= 150u) {
        out->HasPage1 = true;
        PlatSpdCopyTrimmedAscii(out->PartNumber, sizeof(out->PartNumber), &raw[128], 18u);
        out->DramMfrBank = (uint8_t)(raw[148] & 0x7Fu);
        out->DramMfrId = raw[149];
    }

    return true;
}

static inline bool PlatSpdParse(
    const uint8_t *raw,
    size_t len,
    PLAT_SPD_INFO *out
) {
    if (raw == NULL || out == NULL || !PlatSpdLooksValid(raw, len)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (raw[2] == PLAT_SPD_DRAM_DDR4) {
        return PlatSpdParseDdr4(raw, len, out);
    }
    if (raw[2] == PLAT_SPD_DRAM_DDR3) {
        return PlatSpdParseDdr3(raw, len, out);
    }
    return false;
}
