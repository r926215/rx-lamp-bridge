#include "rx_protocol.h"
#include <string.h>

// Fixed tables from libmsglibrary.so (.rodata 0x26fc3 / 0x26fd3), same for every user.
static const uint8_t SELFKEY1[16] = {0x1d, 0x04, 0x11, 0x20, 0x98, 0x75, 0x28, 0x46,
                                     0x0b, 0xaf, 0x43, 0xac, 0xd6, 0xbe, 0x89, 0x8e};
static const uint8_t SELFKEY2[16] = {0x08, 0xd1, 0x11, 0x02, 0x57, 0x89, 0x82, 0x64,
                                     0xb0, 0xfa, 0x34, 0xca, 0x6d, 0xed, 0x98, 0xe8};

static uint16_t crc16_xmodem(const uint8_t *p, size_t n)
{
    uint16_t crc = 0;
    while (n--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (int i = 0; i < 8; i++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static inline uint8_t key_idx(uint8_t v) { return (v & 0x0F) ^ (v >> 4); }

void rx_encode(uint8_t mode, const uint8_t addr[4], uint8_t dev_id, uint8_t pid,
               uint8_t key, const uint8_t args[3], uint32_t rnd, uint8_t flags,
               uint8_t T[RX_PKT_LEN])
{
    const uint8_t *K = mode == 0 ? SELFKEY1 : SELFKEY2;
    T[0] = 0x02; T[1] = 0x01; T[2] = 0x01;      // Flags AD (value patched at the end)
    T[3] = 0x1B; T[4] = 0x03;                   // 27 bytes, Complete 16-bit UUID list
    T[5] = mode == 0 ? 0x48 : 0x44;
    T[6] = mode == 0 ? 0x46 : 0x4C;
    T[7] = 0x4B; T[8] = 0x4A;
    T[9] = 0xFF;
    T[10] = (uint8_t)(pid + 1);
    T[11] = pid;
    memcpy(&T[12], addr, 4);
    T[16] = key;
    T[17] = dev_id;
    T[18] = 0xFF;
    T[19] = pid;
    memcpy(&T[20], args, 3);
    if (key != RX_KEY_PAIR) {                    // step 1: scramble header/args
        uint8_t k = K[key_idx(pid)];
        for (int i = 18; i <= 22; i++) T[i] = (uint8_t)((T[i] ^ k) + K[i - 8]);
    }
    uint16_t crc = crc16_xmodem(&T[9], 13);      // step 2: CRC over [9..21]
    T[23] = crc & 0xFF; T[24] = crc >> 8;
    uint8_t k2 = K[key_idx((uint8_t)(pid + 1))]; // step 3: scramble [9..24]
    for (int i = 9; i <= 24; i++) {
        T[i] = (uint8_t)((T[i] ^ k2) + K[(mode == 0 ? (i - 3) : i) & 0x0F]);
    }
    if (mode == 0) {
        T[25] = 0x10; T[26] = 0x11; T[27] = 0x12;
    } else {
        T[25] = 0xAA; T[26] = rnd & 0xFF; T[27] = (rnd >> 8) & 0xFF;
    }
    T[28] = 0x13; T[29] = 0x14; T[30] = 0x15;
    T[2] = flags;
}

bool rx_decode(const uint8_t T[RX_PKT_LEN], rx_cmd_t *out)
{
    if (T[3] != 0x1B || T[4] != 0x03 || T[7] != 0x4B || T[8] != 0x4A) return false;
    uint8_t mode;
    if (T[5] == 0x48 && T[6] == 0x46) mode = 0;
    else if (T[5] == 0x44 && T[6] == 0x4C) mode = 1;
    else return false;
    const uint8_t *K = mode == 0 ? SELFKEY1 : SELFKEY2;
    uint8_t U[RX_PKT_LEN];
    for (int k2 = 0; k2 < 256; k2++) {           // the stage-3 key byte is not sent: try all
        memcpy(U, T, RX_PKT_LEN);
        for (int i = 9; i <= 24; i++) {
            U[i] = (uint8_t)((uint8_t)(T[i] - K[(mode == 0 ? (i - 3) : i) & 0x0F]) ^ k2);
        }
        if (U[9] != 0xFF || U[10] != (uint8_t)(U[11] + 1)) continue;
        if (K[key_idx(U[10])] != k2) continue;
        if (crc16_xmodem(&U[9], 13) != (uint16_t)(U[23] | (U[24] << 8))) continue;
        out->mode = mode;
        out->pid = U[11];
        memcpy(out->addr, &U[12], 4);
        out->key = U[16];
        out->dev_id = U[17];
        uint8_t a[5];
        memcpy(a, &U[18], 5);
        if (out->key != RX_KEY_PAIR) {
            uint8_t k = K[key_idx(out->pid)];
            for (int i = 0; i < 5; i++) a[i] = (uint8_t)((uint8_t)(a[i] - K[i + 10]) ^ k);
        }
        memcpy(out->args, &a[2], 3);
        return true;
    }
    return false;
}

bool rx_extract(const uint8_t *ad, size_t len, uint8_t out[RX_PKT_LEN])
{
    size_t i = 0;
    while (i + 1 < len) {
        uint8_t l = ad[i];
        if (l == 0 || i + 1 + l > len) break;
        if (ad[i + 1] == 0x03 && l == 27) {
            out[0] = 0x02; out[1] = 0x01; out[2] = 0x1A; out[3] = 0x1B; out[4] = 0x03;
            memcpy(&out[5], &ad[i + 2], 26);
            return (out[7] == 0x4B && out[8] == 0x4A);
        }
        i += (size_t)l + 1;
    }
    return false;
}
