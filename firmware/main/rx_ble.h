// BLE side of the bridge: sends rx packets (NimBLE legacy advertising) and listens
// for other remotes (passive scan) so Matter state can follow the phone app.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Called for every decoded packet from another remote (runs in the NimBLE host task).
typedef void (*rx_heard_cb_t)(const uint8_t addr[4], uint8_t dev_id, uint8_t key,
                              const uint8_t args[3]);

void rx_ble_init(const uint8_t our_addr[4], rx_heard_cb_t heard_cb);
void rx_ble_set_addr(const uint8_t our_addr[4]);

// Queue a command. Coalesced per (dev_id, key) for ON/OFF, brightness and CCT,
// so a Matter level transition doesn't flood the air with stale steps.
void rx_ble_send(uint8_t dev_id, uint8_t key, const uint8_t args[3]);
// Same but never coalesced (pairing, unpairing, console tests).
void rx_ble_send_raw(uint8_t dev_id, uint8_t key, const uint8_t args[3]);

void rx_ble_set_scanning(bool want);   // scan for other remotes
void rx_ble_set_sniff(bool print_all); // print every decoded packet on the console

#ifdef __cplusplus
}
#endif
