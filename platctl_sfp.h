// SPDX-License-Identifier: MIT
#pragma once

// Pure-C SFF-8472 (SFP/SFP+/SFP28) and SFF-8636 (QSFP/QSFP+/QSFP28)
// transceiver EEPROM & DDM validator and decoder.
// Shared between platctl.c and the offline unit test suite.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PLAT_SFP_A0_ADDR            0x50u
#define PLAT_SFP_A2_ADDR            0x51u

#define PLAT_SFP_EE1004_PROTECT_MIN 0x30u
#define PLAT_SFP_EE1004_PROTECT_MAX 0x37u

#define PLAT_SFP_ID_SFP             0x03u
#define PLAT_SFP_ID_QSFP            0x0Cu
#define PLAT_SFP_ID_QSFP_PLUS       0x0Du
#define PLAT_SFP_ID_QSFP28          0x11u

#define PLAT_SFP_DBM_NEG_INF        (-1000000)

typedef struct _PLAT_SFP_INFO {
    uint8_t  Identifier;
    uint8_t  ExtIdentifier;
    uint8_t  Connector;
    uint8_t  Compliance10G;      // SFF-8472 byte 3 (or SFF-8636 byte 131)
    uint8_t  Compliance1G;       // SFF-8472 byte 6
    uint8_t  CableTech;          // SFF-8472 byte 8
    uint8_t  ExtSpecCode;        // SFF-8024 Table 4-4 (byte 36 / byte 192)
    uint32_t NominalBitrateMbps; // Mbps (per-lane for QSFP)
    bool     IsQsfp;             // True for SFF-8636 (QSFP/QSFP+/QSFP28)
    bool     IsCopper;
    bool     IsActiveCable;
    uint16_t WavelengthNm;       // 0 for copper / active cable / unspecified
    uint8_t  LengthSmfKm;        // SMF length in km
    uint8_t  LengthSmf100m;      // SMF length in 100 m units
    uint8_t  LengthOm2_10m;      // OM2 length in 10 m units (SFF-8472)
    uint8_t  LengthOm1_10m;      // OM1 length in 10 m units (SFF-8472)
    uint8_t  LengthCopperM;      // Copper/DAC length in meters (only when IsCopper)
    uint16_t LengthOm4M;         // OM4 length in meters (optical Byte 18*10 / Byte 146*2)
    uint8_t  LengthOm3_10m;      // OM3 length in 10 m units (SFF-8472)
    uint8_t  VendorOui[3];
    char     VendorName[17];
    char     PartNumber[17];
    char     VendorRev[5];
    char     SerialNumber[17];
    char     DateCode[9];
    uint8_t  CcBaseStored;
    uint8_t  CcBaseComputed;
    bool     CcBaseOk;
    uint8_t  CcExtStored;
    uint8_t  CcExtComputed;
    bool     CcExtOk;
    uint8_t  DiagMonType;
    uint8_t  Sff8472Rev;
    bool     DdmImplemented;
    bool     DdmInternalCal;
    bool     DdmExternalCal;
    bool     DdmAddrChangeReq;
    bool     DdmValid;
    bool     DdmHasOpticalPower; // True for SFF-8472 A2h full DDM
    int32_t  TempMilliC;         // Signed milli-Celsius
    uint32_t VccUv;              // Micro-Volts
    uint32_t TxBiasUa;           // Micro-Amperes
    uint32_t TxPowerTenthUw;     // 0.1 micro-Watt units
    uint32_t RxPowerTenthUw;     // 0.1 micro-Watt units
    int32_t  TxPowerMilliDbm;    // Milli-dBm or PLAT_SFP_DBM_NEG_INF
    int32_t  RxPowerMilliDbm;    // Milli-dBm or PLAT_SFP_DBM_NEG_INF
    uint8_t  StatusCtrl;         // A2h+110 (bit2=TX_FAULT, bit1=RX_LOS)
    uint16_t AlarmFlags;         // A2h+112..113
    uint16_t WarningFlags;       // A2h+116..117
} PLAT_SFP_INFO;

static inline bool PlatSfpIsAllowedAddr(uint16_t addr) {
    if (addr > 0x7Fu) {
        return false;
    }
    if (addr >= PLAT_SFP_EE1004_PROTECT_MIN && addr <= PLAT_SFP_EE1004_PROTECT_MAX) {
        return false;
    }
    return true;
}

static inline uint8_t PlatSfpSum8(const uint8_t *buf, size_t len) {
    if (buf == NULL) {
        return 0u;
    }
    uint32_t sum = 0u;
    for (size_t i = 0u; i < len; i++) {
        sum += (uint32_t)buf[i];
    }
    return (uint8_t)(sum & 0xFFu);
}

static inline uint16_t PlatSfpReadBe16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static inline void PlatSfpCopyTrimmedAscii(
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

static inline const char *PlatSfpIdentifierName(uint8_t id) {
    switch (id) {
    case PLAT_SFP_ID_SFP:       return "SFP/SFP+/SFP28";
    case PLAT_SFP_ID_QSFP:      return "QSFP";
    case PLAT_SFP_ID_QSFP_PLUS: return "QSFP+";
    case PLAT_SFP_ID_QSFP28:    return "QSFP28";
    case 0x18u:                 return "QSFP-DD";
    default:                    return "Unknown";
    }
}

static inline const char *PlatSfpConnectorName(uint8_t conn) {
    switch (conn) {
    case 0x00u: return "Unknown";
    case 0x01u: return "SC";
    case 0x07u: return "LC";
    case 0x0Bu: return "Optical Pigtail";
    case 0x0Cu: return "MPO 1x12";
    case 0x0Du: return "MPO 2x16";
    case 0x21u: return "Copper Pigtail";
    case 0x22u: return "RJ45";
    case 0x23u: return "No Separable Connector";
    default:    return "Other";
    }
}

static inline const char *PlatSfpExtComplianceName(uint8_t code) {
    switch (code) {
    case 0x00u: return "Unspecified";
    case 0x01u: return "100G AOC / 25GAUI C2M AOC";
    case 0x02u: return "100GBASE-SR4 / 25GBASE-SR";
    case 0x03u: return "100GBASE-LR4 / 25GBASE-LR";
    case 0x04u: return "100GBASE-ER4 / 25GBASE-ER";
    case 0x05u: return "100GBASE-SR10";
    case 0x06u: return "100G CWDM4";
    case 0x07u: return "100G PSM4";
    case 0x08u: return "100G ACC / 25GAUI C2M ACC";
    case 0x0Bu: return "100GBASE-CR4 / 25GBASE-CR CA-L";
    case 0x0Cu: return "25GBASE-CR CA-S";
    case 0x0Du: return "25GBASE-CR CA-N";
    case 0x16u: return "10GBASE-T with SFI";
    case 0x18u: return "100G AOC / 25GAUI C2M AOC (1e-12)";
    case 0x19u: return "100G ACC / 25GAUI C2M ACC (1e-12)";
    case 0x1Cu: return "10GBASE-T Short Reach";
    default:    return "Other";
    }
}

// Pure-integer fixed-point conversion from 0.1 uW optical power to milli-dBm:
// dBm = 10 * log10(tenthUw / 10000). Max error < 0.002 dB across 1..65535.
static inline int32_t PlatSfpTenthUwToMilliDbm(uint32_t tenthUw) {
    static const int32_t kLog10MantTable[33] = {
        0,    134,  263,  389,  512,  631,  746,  859,
        969,  1076, 1181, 1283, 1383, 1481, 1576, 1669,
        1761, 1850, 1938, 2024, 2109, 2191, 2272, 2352,
        2430, 2507, 2583, 2657, 2730, 2802, 2872, 2942,
        3010
    };
    if (tenthUw == 0u) {
        return PLAT_SFP_DBM_NEG_INF;
    }

    uint32_t k = 0u;
    uint32_t tmp = tenthUw;
    while (tmp > 1u) {
        tmp >>= 1;
        k++;
    }

    uint32_t norm = (k <= 16u) ? (tenthUw << (16u - k)) : (tenthUw >> (k - 16u));
    uint32_t frac = norm - 65536u;
    uint32_t idx = frac >> 11;
    uint32_t rem = frac & 0x7FFu;

    int32_t lo = kLog10MantTable[idx];
    int32_t hi = kLog10MantTable[idx + 1u];
    int32_t logMant = lo + (int32_t)(((int64_t)(hi - lo) * (int64_t)rem + 1024) / 2048);
    int32_t logExp = (int32_t)(((int64_t)k * 3010300 + 500) / 1000);
    return logExp + logMant - 40000;
}

static inline bool PlatSfpLooksValid(const uint8_t *a0, size_t len) {
    if (a0 == NULL || len < 96u) {
        return false;
    }

    uint8_t id = a0[0];
    if (id == PLAT_SFP_ID_SFP) {
        if (a0[1] != 0x04u) {
            return false;
        }
        if (PlatSfpSum8(&a0[0], 63u) != a0[63]) {
            return false;
        }
        if (PlatSfpSum8(&a0[64], 31u) != a0[95]) {
            return false;
        }
        return true;
    }

    if (id == PLAT_SFP_ID_QSFP || id == PLAT_SFP_ID_QSFP_PLUS || id == PLAT_SFP_ID_QSFP28) {
        if (len < 224u) {
            return false;
        }
        if (a0[128] != id) {
            return false;
        }
        if (PlatSfpSum8(&a0[128], 63u) != a0[191]) {
            return false;
        }
        if (PlatSfpSum8(&a0[192], 31u) != a0[223]) {
            return false;
        }
        return true;
    }

    return false;
}

static inline bool PlatSfpParseSff8472(
    const uint8_t *a0,
    size_t a0Len,
    const uint8_t *a2,
    size_t a2Len,
    PLAT_SFP_INFO *out
) {
    if (a0 == NULL || out == NULL || a0Len < 96u) {
        return false;
    }
    if (a0[0] != PLAT_SFP_ID_SFP || a0[1] != 0x04u) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->Identifier = a0[0];
    out->ExtIdentifier = a0[1];
    out->Connector = a0[2];
    out->Compliance10G = a0[3];
    out->Compliance1G = a0[6];
    out->CableTech = a0[8];
    out->ExtSpecCode = a0[36];

    out->IsQsfp = false;
    if (a0[12] == 0xFFu) {
        out->NominalBitrateMbps = (a0[66] != 0u) ? ((uint32_t)a0[66] * 250u) : 0u;
    } else {
        out->NominalBitrateMbps = (uint32_t)a0[12] * 100u;
    }

    out->LengthSmfKm = a0[14];
    out->LengthSmf100m = a0[15];
    out->LengthOm2_10m = a0[16];
    out->LengthOm1_10m = a0[17];
    out->LengthOm3_10m = a0[19];

    out->IsActiveCable = ((a0[8] & 0x08u) != 0u);
    out->IsCopper = (((a0[8] & 0x0Cu) != 0u) || a0[2] == 0x21u);
    if (out->IsCopper) {
        out->LengthCopperM = a0[18];
        out->LengthOm4M = 0u;
        out->WavelengthNm = 0u;
    } else {
        out->LengthCopperM = 0u;
        out->LengthOm4M = (uint16_t)((uint32_t)a0[18] * 10u);
        out->WavelengthNm = PlatSfpReadBe16(&a0[60]);
    }

    out->VendorOui[0] = a0[37];
    out->VendorOui[1] = a0[38];
    out->VendorOui[2] = a0[39];
    PlatSfpCopyTrimmedAscii(out->VendorName, sizeof(out->VendorName), &a0[20], 16u);
    PlatSfpCopyTrimmedAscii(out->PartNumber, sizeof(out->PartNumber), &a0[40], 16u);
    PlatSfpCopyTrimmedAscii(out->VendorRev, sizeof(out->VendorRev), &a0[56], 4u);
    PlatSfpCopyTrimmedAscii(out->SerialNumber, sizeof(out->SerialNumber), &a0[68], 16u);
    PlatSfpCopyTrimmedAscii(out->DateCode, sizeof(out->DateCode), &a0[84], 8u);

    out->CcBaseStored = a0[63];
    out->CcBaseComputed = PlatSfpSum8(&a0[0], 63u);
    out->CcBaseOk = (out->CcBaseComputed == out->CcBaseStored);

    out->CcExtStored = a0[95];
    out->CcExtComputed = PlatSfpSum8(&a0[64], 31u);
    out->CcExtOk = (out->CcExtComputed == out->CcExtStored);

    out->DiagMonType = a0[92];
    out->Sff8472Rev = a0[94];
    out->DdmImplemented = ((a0[92] & 0x40u) != 0u);
    out->DdmInternalCal = ((a0[92] & 0x20u) != 0u);
    out->DdmExternalCal = ((a0[92] & 0x10u) != 0u);
    out->DdmAddrChangeReq = ((a0[92] & 0x04u) != 0u);

    if (a2 != NULL && a2Len >= 128u &&
        out->DdmImplemented && out->DdmInternalCal && !out->DdmAddrChangeReq) {
        int16_t rawTemp = (int16_t)PlatSfpReadBe16(&a2[96]);
        uint16_t rawVcc = PlatSfpReadBe16(&a2[98]);
        uint16_t rawBias = PlatSfpReadBe16(&a2[100]);
        uint16_t rawTxp = PlatSfpReadBe16(&a2[102]);
        uint16_t rawRxp = PlatSfpReadBe16(&a2[104]);

        out->DdmValid = true;
        out->DdmHasOpticalPower = true;
        out->TempMilliC = ((int32_t)rawTemp * 1000) / 256;
        out->VccUv = (uint32_t)rawVcc * 100u;
        out->TxBiasUa = (uint32_t)rawBias * 2u;
        out->TxPowerTenthUw = (uint32_t)rawTxp;
        out->RxPowerTenthUw = (uint32_t)rawRxp;
        out->TxPowerMilliDbm = PlatSfpTenthUwToMilliDbm(out->TxPowerTenthUw);
        out->RxPowerMilliDbm = PlatSfpTenthUwToMilliDbm(out->RxPowerTenthUw);
        out->StatusCtrl = a2[110];
        out->AlarmFlags = PlatSfpReadBe16(&a2[112]);
        out->WarningFlags = PlatSfpReadBe16(&a2[116]);
    }

    return true;
}

static inline bool PlatSfpParseSff8636(
    const uint8_t *a0,
    size_t a0Len,
    PLAT_SFP_INFO *out
) {
    if (a0 == NULL || out == NULL || a0Len < 224u) {
        return false;
    }
    uint8_t id = a0[0];
    if (id != PLAT_SFP_ID_QSFP && id != PLAT_SFP_ID_QSFP_PLUS && id != PLAT_SFP_ID_QSFP28) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->Identifier = id;
    out->ExtIdentifier = a0[129];
    out->Connector = a0[130];
    out->Compliance10G = a0[131];
    out->ExtSpecCode = a0[192];

    out->IsQsfp = true;
    if (a0[140] == 0xFFu) {
        out->NominalBitrateMbps = (a0[222] != 0u) ? ((uint32_t)a0[222] * 250u) : 0u;
    } else {
        out->NominalBitrateMbps = (uint32_t)a0[140] * 100u;
    }

    out->LengthSmfKm = a0[142];
    uint8_t devTech = (uint8_t)(a0[147] >> 4);
    out->IsActiveCable = (devTech >= 0x0Cu || (a0[131] & 0x01u) != 0u);
    out->IsCopper = (a0[130] == 0x21u || devTech >= 0x0Au);
    if (out->IsCopper) {
        out->LengthCopperM = a0[146];
        out->LengthOm4M = 0u;
        out->WavelengthNm = 0u;
    } else {
        out->LengthCopperM = 0u;
        out->LengthOm4M = (uint16_t)((uint32_t)a0[146] * 2u);
        uint16_t rawWl = PlatSfpReadBe16(&a0[186]);
        out->WavelengthNm = (uint16_t)(rawWl / 20u);
    }

    out->VendorOui[0] = a0[165];
    out->VendorOui[1] = a0[166];
    out->VendorOui[2] = a0[167];
    PlatSfpCopyTrimmedAscii(out->VendorName, sizeof(out->VendorName), &a0[148], 16u);
    PlatSfpCopyTrimmedAscii(out->PartNumber, sizeof(out->PartNumber), &a0[168], 16u);
    PlatSfpCopyTrimmedAscii(out->VendorRev, sizeof(out->VendorRev), &a0[184], 2u);
    PlatSfpCopyTrimmedAscii(out->SerialNumber, sizeof(out->SerialNumber), &a0[196], 16u);
    PlatSfpCopyTrimmedAscii(out->DateCode, sizeof(out->DateCode), &a0[212], 8u);

    out->CcBaseStored = a0[191];
    out->CcBaseComputed = PlatSfpSum8(&a0[128], 63u);
    out->CcBaseOk = (out->CcBaseComputed == out->CcBaseStored);

    out->CcExtStored = a0[223];
    out->CcExtComputed = PlatSfpSum8(&a0[192], 31u);
    out->CcExtOk = (out->CcExtComputed == out->CcExtStored);

    out->DiagMonType = a0[220];
    // Lower Page 00h bytes 22..23 (Temp) and 26..27 (Vcc) when not flat-mem only
    if ((a0[2] & 0x04u) == 0u &&
        (a0[22] != 0u || a0[23] != 0u || a0[26] != 0u || a0[27] != 0u)) {
        int16_t rawTemp = (int16_t)PlatSfpReadBe16(&a0[22]);
        uint16_t rawVcc = PlatSfpReadBe16(&a0[26]);
        out->DdmImplemented = true;
        out->DdmInternalCal = true;
        out->DdmValid = true;
        out->DdmHasOpticalPower = false;
        out->TempMilliC = ((int32_t)rawTemp * 1000) / 256;
        out->VccUv = (uint32_t)rawVcc * 100u;
    }

    return true;
}

static inline bool PlatSfpParse(
    const uint8_t *a0,
    size_t a0Len,
    const uint8_t *a2,
    size_t a2Len,
    PLAT_SFP_INFO *out
) {
    if (a0 == NULL || out == NULL || a0Len < 96u) {
        return false;
    }
    if (a0[0] == PLAT_SFP_ID_SFP) {
        return PlatSfpParseSff8472(a0, a0Len, a2, a2Len, out);
    }
    if (a0[0] == PLAT_SFP_ID_QSFP ||
        a0[0] == PLAT_SFP_ID_QSFP_PLUS ||
        a0[0] == PLAT_SFP_ID_QSFP28) {
        return PlatSfpParseSff8636(a0, a0Len, out);
    }
    return false;
}

static inline void PlatSfpFormatCompliance(
    const PLAT_SFP_INFO *info,
    char *buf,
    size_t bufSize
) {
    if (buf == NULL || bufSize == 0u) {
        return;
    }
    buf[0] = '\0';
    if (info == NULL) {
        return;
    }
    if (info->ExtSpecCode != 0u) {
        snprintf(buf, bufSize, "0x%02X (%s)",
            (unsigned int)info->ExtSpecCode,
            PlatSfpExtComplianceName(info->ExtSpecCode));
        return;
    }

    size_t used = 0u;
    bool isQsfp = info->IsQsfp ||
                  info->Identifier == PLAT_SFP_ID_QSFP ||
                  info->Identifier == PLAT_SFP_ID_QSFP_PLUS ||
                  info->Identifier == PLAT_SFP_ID_QSFP28;
    if (isQsfp) {
        // SFF-8636 Byte 131: 40G Ethernet compliance bits (bit 7 = Extended flag, not 10GBASE-ER)
        static const struct { uint8_t bit; const char *name; } k40g[] = {
            { 0x08u, "40GBASE-CR4" },
            { 0x04u, "40GBASE-SR4" },
            { 0x02u, "40GBASE-LR4" },
            { 0x01u, "40G-Active-Cable" }
        };
        for (size_t i = 0u; i < sizeof(k40g) / sizeof(k40g[0]); i++) {
            if ((info->Compliance10G & k40g[i].bit) != 0u) {
                int n = snprintf(buf + used, bufSize - used, "%s%s",
                    (used > 0u) ? ", " : "", k40g[i].name);
                if (n > 0 && (size_t)n < (bufSize - used)) {
                    used += (size_t)n;
                }
            }
        }
        if (used == 0u) {
            snprintf(buf, bufSize, "Unspecified");
        }
        return;
    }

    static const struct { uint8_t bit; const char *name; } k10g[] = {
        { 0x80u, "10GBASE-ER" },
        { 0x40u, "10GBASE-LRM" },
        { 0x20u, "10GBASE-LR" },
        { 0x10u, "10GBASE-SR" }
    };
    static const struct { uint8_t bit; const char *name; } k1g[] = {
        { 0x08u, "1000BASE-T" },
        { 0x04u, "1000BASE-CX" },
        { 0x02u, "1000BASE-LX" },
        { 0x01u, "1000BASE-SX" }
    };

    for (size_t i = 0u; i < sizeof(k10g) / sizeof(k10g[0]); i++) {
        if ((info->Compliance10G & k10g[i].bit) != 0u) {
            int n = snprintf(buf + used, bufSize - used, "%s%s",
                (used > 0u) ? ", " : "", k10g[i].name);
            if (n > 0 && (size_t)n < (bufSize - used)) {
                used += (size_t)n;
            }
        }
    }
    for (size_t i = 0u; i < sizeof(k1g) / sizeof(k1g[0]); i++) {
        if ((info->Compliance1G & k1g[i].bit) != 0u) {
            int n = snprintf(buf + used, bufSize - used, "%s%s",
                (used > 0u) ? ", " : "", k1g[i].name);
            if (n > 0 && (size_t)n < (bufSize - used)) {
                used += (size_t)n;
            }
        }
    }
    if ((info->CableTech & 0x04u) != 0u) {
        int n = snprintf(buf + used, bufSize - used, "%sPassive Copper",
            (used > 0u) ? ", " : "");
        if (n > 0 && (size_t)n < (bufSize - used)) {
            used += (size_t)n;
        }
    } else if ((info->CableTech & 0x08u) != 0u) {
        int n = snprintf(buf + used, bufSize - used, "%sActive Cable",
            (used > 0u) ? ", " : "");
        if (n > 0 && (size_t)n < (bufSize - used)) {
            used += (size_t)n;
        }
    }
    if (used == 0u) {
        snprintf(buf, bufSize, "Unspecified");
    }
}
