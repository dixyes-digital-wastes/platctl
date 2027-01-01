// SPDX-License-Identifier: MIT
#pragma once

// Pure-C read-only protocol framing, SMBus CRC-8 PEC validation, and field
// decoders for Huawei Qingyun W510-compatible Embedded Controller (I2C 0x38).
// Shared between platctl.c and the offline unit test suite.
//
// Strictly READ-ONLY: only non-destructive query commands are defined here.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "plat_i2c_ioctl.h"

#define PLAT_EC_DEFAULT_ADDR              0x38u
#define PLAT_EC_DEFAULT_SPEED_HZ          100000u

#define PLAT_EC_ADDR_MIN                  0x08u
#define PLAT_EC_ADDR_MAX                  0x77u
#define PLAT_EC_EE1004_PROTECT_MIN        0x30u
#define PLAT_EC_EE1004_PROTECT_MAX        0x37u

// EC command types
#define PLAT_EC_TYPE_SYS                  0x03u
#define PLAT_EC_TYPE_INFO                 0x06u

// Strictly read-only EC query command IDs
#define PLAT_EC_CMD_VERSION               0x81u // type=0x06, tx_len=0, expectedDataLen=5
#define PLAT_EC_CMD_MFG_MODE              0xBBu // type=0x03, tx_len=1 {0x02}, expectedDataLen=1
#define PLAT_EC_CMD_AC_RECOVERY           0xBAu // type=0x03, tx_len=1 {0x03}, expectedDataLen=1
#define PLAT_EC_CMD_HANG_STATUS           0xBDu // type=0x03, tx_len=1 {0x00}, expectedDataLen=1
#define PLAT_EC_CMD_WDT_TIMEOUT_COUNT     0x55u // type=0x03, tx_len=3 {0x04,0x00,0x00}, expectedDataLen=1
#define PLAT_EC_CMD_FAN_FAULT_SOURCE      0xC1u // type=0x03, tx_len=0, expectedDataLen=1

// Strictly read-only sub-command selector bytes
#define PLAT_EC_SUB_MFG_GET               0x02u
#define PLAT_EC_SUB_AC_RECOVERY_GET       0x03u
#define PLAT_EC_SUB_HANG_STATUS_GET       0x00u
#define PLAT_EC_SUB_WDT_TIMEOUT_COUNT_GET 0x04u

// Response errFlag bit 6: command locked by EC after ExitBootServices
#define PLAT_EC_ERR_OS_LOCKED             0x40u

#define PLAT_EC_TX_HEADER_LEN             3u
#define PLAT_EC_MAX_TX_PAYLOAD            (PLAT_I2C_MAX_XFER_BYTES - PLAT_EC_TX_HEADER_LEN)
#define PLAT_EC_MAX_RX_DATA               (PLAT_I2C_MAX_XFER_BYTES - 3u)

typedef enum _PLAT_EC_STATUS {
    PLAT_EC_OK        = 0,
    PLAT_EC_OS_LOCKED = 1,
    PLAT_EC_ERR_FLAG  = 2,
    PLAT_EC_BAD_PEC   = 3,
    PLAT_EC_BAD_LEN   = 4,
    PLAT_EC_BAD_PARAM = 5
} PLAT_EC_STATUS;

typedef struct _PLAT_EC_RESPONSE {
    uint8_t ErrFlag;
    uint8_t DataLen;
    uint8_t PecRead;
    uint8_t PecComputed;
    uint8_t Data[PLAT_EC_MAX_RX_DATA];
} PLAT_EC_RESPONSE;

// Allow standard 7-bit I2C addresses 0x08..0x77 EXCEPT EE1004 SPD SWP/page
// range 0x30..0x37 so --addr can never trip DDR4 write-protect addresses.
static inline bool PlatEcIsAllowedAddr(uint16_t addr) {
    if (addr < PLAT_EC_ADDR_MIN || addr > PLAT_EC_ADDR_MAX) {
        return false;
    }
    if (addr >= PLAT_EC_EE1004_PROTECT_MIN && addr <= PLAT_EC_EE1004_PROTECT_MAX) {
        return false;
    }
    return true;
}

// Standard SMBus CRC-8 PEC update: poly 0x07 (x^8 + x^2 + x + 1), init 0x00,
// MSB-first, no reflection, no final XOR.
static inline uint8_t PlatEcCrc8Update(uint8_t crc, const uint8_t *buf, size_t len) {
    if (buf == NULL || len == 0u) {
        return crc;
    }
    for (size_t i = 0u; i < len; i++) {
        crc = (uint8_t)(crc ^ buf[i]);
        for (int bit = 0; bit < 8; bit++) {
            if ((crc & 0x80u) != 0u) {
                crc = (uint8_t)((((unsigned int)crc) << 1) ^ 0x07u);
            } else {
                crc = (uint8_t)(((unsigned int)crc) << 1);
            }
        }
    }
    return crc;
}

// Compute SMBus PEC over combined Write + Repeated-START + Read transaction:
// (addr7 << 1), tx[0..txLen-1], (addr7 << 1) | 1, rx[0..rxPecDataLen-1].
static inline uint8_t PlatEcCalcPec(
    uint8_t addr7,
    const uint8_t *tx,
    size_t txLen,
    const uint8_t *rx,
    size_t rxPecDataLen
) {
    uint8_t writeAddr = (uint8_t)(((unsigned int)(addr7 & 0x7Fu)) << 1);
    uint8_t readAddr = (uint8_t)(writeAddr | 0x01u);
    uint8_t crc = 0x00u;
    crc = PlatEcCrc8Update(crc, &writeAddr, 1u);
    crc = PlatEcCrc8Update(crc, tx, txLen);
    crc = PlatEcCrc8Update(crc, &readAddr, 1u);
    crc = PlatEcCrc8Update(crc, rx, rxPecDataLen);
    return crc;
}

// Build TX frame: [type, cmd, payloadLen, payload[0..payloadLen-1]].
static inline bool PlatEcBuildRequest(
    uint8_t type,
    uint8_t cmd,
    const uint8_t *payload,
    uint8_t payloadLen,
    uint8_t *outTx,
    size_t outCap,
    size_t *outTxLen
) {
    if (outTx == NULL || outTxLen == NULL) {
        return false;
    }
    if (payloadLen > 0u && payload == NULL) {
        return false;
    }
    size_t totalLen = PLAT_EC_TX_HEADER_LEN + (size_t)payloadLen;
    if (totalLen > PLAT_I2C_MAX_XFER_BYTES || totalLen > outCap) {
        return false;
    }
    outTx[0] = type;
    outTx[1] = cmd;
    outTx[2] = payloadLen;
    if (payloadLen > 0u) {
        memcpy(&outTx[PLAT_EC_TX_HEADER_LEN], payload, payloadLen);
    }
    *outTxLen = totalLen;
    return true;
}

// Parse & verify an EC RX frame. PEC is strictly validated BEFORE inspecting
// errFlag so bogus responses from non-EC devices fail with PLAT_EC_BAD_PEC.
static inline PLAT_EC_STATUS PlatEcParseResponse(
    uint8_t addr7,
    const uint8_t *tx,
    size_t txLen,
    uint8_t expectedDataLen,
    const uint8_t *rx,
    size_t rxLen,
    PLAT_EC_RESPONSE *outResp
) {
    if (outResp != NULL) {
        memset(outResp, 0, sizeof(*outResp));
    }
    if (outResp == NULL ||
        tx == NULL || txLen < PLAT_EC_TX_HEADER_LEN || txLen > PLAT_I2C_MAX_XFER_BYTES ||
        rx == NULL || rxLen == 0u ||
        addr7 > 0x7Fu ||
        expectedDataLen > PLAT_EC_MAX_RX_DATA) {
        return PLAT_EC_BAD_PARAM;
    }

    uint8_t actualLen = 0u;
    size_t rxPecDataLen = 0u;
    uint8_t pecRead = 0u;

    if (expectedDataLen == 0u) {
        if (rxLen < 2u) {
            return PLAT_EC_BAD_LEN;
        }
        rxPecDataLen = 1u;
        pecRead = rx[1];
    } else {
        if (rxLen < 3u) {
            return PLAT_EC_BAD_LEN;
        }
        actualLen = rx[1];
        if (actualLen > expectedDataLen || (size_t)actualLen + 2u >= rxLen) {
            return PLAT_EC_BAD_LEN;
        }
        rxPecDataLen = (size_t)actualLen + 2u;
        pecRead = rx[rxPecDataLen];
    }

    uint8_t pecComputed = PlatEcCalcPec(addr7, tx, txLen, rx, rxPecDataLen);
    outResp->ErrFlag = rx[0];
    outResp->DataLen = actualLen;
    outResp->PecRead = pecRead;
    outResp->PecComputed = pecComputed;

    if (pecRead != pecComputed) {
        return PLAT_EC_BAD_PEC;
    }

    if (actualLen > 0u) {
        memcpy(outResp->Data, &rx[2], actualLen);
    }

    if ((rx[0] & PLAT_EC_ERR_OS_LOCKED) != 0u) {
        return PLAT_EC_OS_LOCKED;
    }
    if (rx[0] != 0u) {
        return PLAT_EC_ERR_FLAG;
    }
    return PLAT_EC_OK;
}

// Extract printable ASCII version string (stopping at first NUL if present).
// Rejects empty, whitespace-only, non-printable, 0xFF, and 0xEA garbage.
static inline bool PlatEcDecodeVersion(
    const uint8_t *data,
    size_t len,
    char *outVer,
    size_t outCap
) {
    if (outVer != NULL && outCap > 0u) {
        outVer[0] = '\0';
    }
    if (data == NULL || len == 0u || outVer == NULL || outCap < 2u) {
        return false;
    }

    size_t strLen = 0u;
    bool hasGraphic = false;
    for (size_t i = 0u; i < len; i++) {
        uint8_t ch = data[i];
        if (ch == 0x00u) {
            break;
        }
        if (ch < 0x20u || ch > 0x7Eu) {
            return false;
        }
        if (ch > 0x20u) {
            hasGraphic = true;
        }
        strLen++;
    }

    if (strLen == 0u || !hasGraphic || strLen >= outCap) {
        return false;
    }

    memcpy(outVer, data, strLen);
    outVer[strLen] = '\0';
    return true;
}

static inline const char *PlatEcAcRecoveryName(uint8_t mode) {
    switch (mode) {
    case 0u: return "Power On";
    case 1u: return "Last State";
    case 2u: return "Power Off";
    default: return "Unknown";
    }
}
