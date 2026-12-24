// Feedback on an on-board WS2812 LED. Does nothing when CONFIG_RX_LED_GPIO is -1.
#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Background state: blinking red while offline, green for a few seconds once online, then off.
// Signals interrupt it briefly.
typedef enum {
    RX_LED_COMMAND,  // one white flash: lamp switched (any source) or console command
    RX_LED_PAIR,     // three blue flashes: pairing command queued
} rx_led_signal_t;

void rx_led_init(void);
void rx_led_signal(rx_led_signal_t s);   // returns immediately, any task
void rx_led_set_online(bool online);     // on Wi-Fi and added to Google Home; any task

#ifdef __cplusplus
}
#endif
