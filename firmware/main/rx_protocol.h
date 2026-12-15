// rx_lightcontrol (com.deep.smartmeicontrol) BLE advertising protocol.
// C port of DELI_Pack_Encode() from libmsglibrary.so, see docs/protocol.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RX_PKT_LEN 31          // full advertising payload incl. Flags AD
#define RX_DEV_ALL 0xFF        // dev_id that addresses every light of a remote

enum {
    RX_KEY_PAIR       = 0xB4,  // args AA 66 55 (AA EE 55 for light type 5)
    RX_KEY_UNPAIR     = 0xB0,
    RX_KEY_ON         = 0xB3,
    RX_KEY_OFF        = 0xB2,
    RX_KEY_BRIGHTNESS = 0xB5,  // args 00, v>>8, v&FF ; v = 0..1000
    RX_KEY_CCT        = 0xB7,  // args 00, v>>8, v&FF ; v = 0..1000
    RX_KEY_RGB        = 0xCA,
};

typedef struct {
    uint8_t mode;      // 0 or 1 (the app always sends both)
    uint8_t addr[4];   // the remote's address
    uint8_t dev_id;
    uint8_t pid;       // rolling counter
    uint8_t key;
    uint8_t args[3];
} rx_cmd_t;

// Build one packet. flags = Flags AD value to put on air (the phone sends 0x1A).
void rx_encode(uint8_t mode, const uint8_t addr[4], uint8_t dev_id, uint8_t pid,
               uint8_t key, const uint8_t args[3], uint32_t rnd, uint8_t flags,
               uint8_t out[RX_PKT_LEN]);

// Decode a 31-byte packet (Flags byte ignored). Returns false if it isn't one of ours
// or the CRC/consistency checks fail.
bool rx_decode(const uint8_t in[RX_PKT_LEN], rx_cmd_t *out);

// Search raw advertising data (AD structures) for the 26-byte UUID list and
// rebuild a 31-byte packet for rx_decode(). Returns true if found.
bool rx_extract(const uint8_t *ad, size_t len, uint8_t out[RX_PKT_LEN]);

#ifdef __cplusplus
}
#endif
