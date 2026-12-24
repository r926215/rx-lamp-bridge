// Short / long press detection for one button. Plain C without ESP-IDF, so
// firmware/test/button_test.c can run it on a PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RX_BUTTON_DEBOUNCE_MS 30
#define RX_BUTTON_LONG_MS 3000     // held this long = long press
#define RX_BUTTON_REPEAT_MS 1500   // still held: long press again every ...

typedef enum { RX_BUTTON_NONE, RX_BUTTON_SHORT, RX_BUTTON_LONG } rx_button_event_t;

typedef struct {
    bool ready;       // seen released at least once
    bool long_sent;
    uint32_t down_ms, up_ms;
} rx_button_t;        // start with all zeros: a button held at power-up is ignored

// Call once per sample, dt_ms after the previous one. SHORT is reported on release,
// LONG while the button is still down.
rx_button_event_t rx_button_step(rx_button_t *b, bool pressed, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif
