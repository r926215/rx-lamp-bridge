// BLE side of the bridge: sends rx packets (NimBLE legacy advertising). It never scans.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void rx_ble_init(const uint8_t our_addr[4]);
void rx_ble_set_addr(const uint8_t our_addr[4]);

// Queue a command. Coalesced per (dev_id, key) for ON/OFF, brightness and CCT,
// so a Matter level transition doesn't flood the air with stale steps.
void rx_ble_send(uint8_t dev_id, uint8_t key, const uint8_t args[3]);
// Same but never coalesced (pairing, unpairing, console tests).
void rx_ble_send_raw(uint8_t dev_id, uint8_t key, const uint8_t args[3]);

#ifdef __cplusplus
}
#endif
