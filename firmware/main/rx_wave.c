#include "rx_wave.h"

bool rx_wave_step(rx_wave_t *w, bool covered, uint32_t dt_ms)
{
    if (!covered) {
        w->covered_ms = 0;
        if (w->clear_ms < RX_WAVE_REARM_MS) w->clear_ms += dt_ms;
        if (w->clear_ms >= RX_WAVE_REARM_MS) w->armed = true;
        return false;
    }
    w->clear_ms = 0;
    if (w->covered_ms < RX_WAVE_MIN_MS) w->covered_ms += dt_ms;
    if (!w->armed || w->covered_ms < RX_WAVE_MIN_MS) return false;
    w->armed = false;
    return true;
}
