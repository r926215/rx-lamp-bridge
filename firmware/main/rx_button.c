#include "rx_button.h"

rx_button_event_t rx_button_step(rx_button_t *b, bool pressed, uint32_t dt_ms)
{
    if (pressed) {
        b->up_ms = 0;
        if (!b->ready) return RX_BUTTON_NONE;
        b->down_ms += dt_ms;
        if (b->down_ms < RX_BUTTON_LONG_MS) return RX_BUTTON_NONE;
        b->down_ms -= RX_BUTTON_REPEAT_MS;   // reaches LONG_MS again after REPEAT_MS
        b->long_sent = true;
        return RX_BUTTON_LONG;
    }
    if (b->up_ms < RX_BUTTON_DEBOUNCE_MS) b->up_ms += dt_ms;
    if (b->up_ms < RX_BUTTON_DEBOUNCE_MS) return RX_BUTTON_NONE;   // maybe contact bounce
    bool is_short = b->ready && !b->long_sent && b->down_ms >= RX_BUTTON_DEBOUNCE_MS;
    b->ready = true;
    b->long_sent = false;
    b->down_ms = 0;
    return is_short ? RX_BUTTON_SHORT : RX_BUTTON_NONE;
}
