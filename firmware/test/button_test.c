// Host test for rx_button.c:
//   gcc -O2 -o /tmp/button_test firmware/test/button_test.c firmware/main/rx_button.c && /tmp/button_test
#include <stdio.h>
#include "../main/rx_button.h"

static int s_failed, s_short, s_long;

static void feed(rx_button_t *b, bool pressed, int ms)   // 10 ms samples, like button_task()
{
    for (int t = 0; t < ms; t += 10) {
        rx_button_event_t e = rx_button_step(b, pressed, 10);
        s_short += e == RX_BUTTON_SHORT;
        s_long += e == RX_BUTTON_LONG;
    }
}

static void check(const char *what, int want_short, int want_long)
{
    int ok = s_short == want_short && s_long == want_long;
    printf("%s %s: short %d/%d, long %d/%d\n", ok ? "ok  " : "FAIL", what, s_short, want_short,
           s_long, want_long);
    if (!ok) s_failed = 1;
    s_short = s_long = 0;
}

int main(void)
{
    rx_button_t b = {0};
    feed(&b, true, 10000);
    feed(&b, false, 500);
    check("held at power-up", 0, 0);

    feed(&b, true, 200);
    check("not released yet", 0, 0);
    feed(&b, false, 500);
    check("short press", 1, 0);

    feed(&b, true, 10);
    feed(&b, false, 500);
    check("10 ms blip", 0, 0);

    feed(&b, true, 20);   // bouncing contacts, down and up
    feed(&b, false, 10);
    feed(&b, true, 200);
    feed(&b, false, 10);
    feed(&b, true, 10);
    feed(&b, false, 500);
    check("bouncing press", 1, 0);

    feed(&b, true, 2900);
    feed(&b, false, 500);
    check("just under 3 s", 1, 0);

    feed(&b, true, 3000);
    check("long press fires while held", 0, 1);
    feed(&b, false, 500);
    check("release after long press", 0, 0);

    feed(&b, true, 6000);   // at 3.0, 4.5 and 6.0 s
    feed(&b, false, 500);
    check("held 6 s repeats", 0, 3);

    feed(&b, true, 200);
    feed(&b, false, 500);
    check("short press after that", 1, 0);
    return s_failed;
}
