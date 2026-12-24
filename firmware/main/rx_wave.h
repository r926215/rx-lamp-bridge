// Turns "something is in front of the sensor" samples into one event per wave or cover.
// Plain C without ESP-IDF, so firmware/test/wave_test.c can run it on a PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RX_WAVE_MIN_MS 20      // shorter blips are noise
#define RX_WAVE_REARM_MS 300   // must be clear this long before the next event

typedef struct {
    bool armed;
    uint32_t covered_ms, clear_ms;
} rx_wave_t;   // start with all zeros: a sensor blocked at power-up doesn't trigger

// Call once per sample, dt_ms after the previous one. Returns true once per wave.
bool rx_wave_step(rx_wave_t *w, bool covered, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif
