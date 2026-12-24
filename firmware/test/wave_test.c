// Host test for rx_wave.c:
//   gcc -O2 -o /tmp/wave_test firmware/test/wave_test.c firmware/main/rx_wave.c && /tmp/wave_test
#include <stdio.h>
#include "../main/rx_wave.h"

static int s_failed;

static int feed(rx_wave_t *w, bool covered, int ms)   // 10 ms samples, like wave_task()
{
    int events = 0;
    for (int t = 0; t < ms; t += 10) events += rx_wave_step(w, covered, 10);
    return events;
}

static void check(const char *what, int got, int want)
{
    printf("%s %s: %d event(s), expected %d\n", got == want ? "ok  " : "FAIL", what, got, want);
    if (got != want) s_failed = 1;
}

int main(void)
{
    rx_wave_t w = {0};
    check("blocked at power-up", feed(&w, true, 5000), 0);
    check("then cleared", feed(&w, false, 1000), 0);
    check("quick wave", feed(&w, true, 80), 1);
    check("after the wave", feed(&w, false, 1000), 0);
    check("covered for 10 s", feed(&w, true, 10000), 1);
    feed(&w, false, 1000);
    check("10 ms blip", feed(&w, true, 10) + feed(&w, false, 1000), 0);

    int n = 0;   // spread fingers: several short gaps are still one wave
    for (int i = 0; i < 4; i++) n += feed(&w, true, 40) + feed(&w, false, 60);
    check("one wave with gaps", n, 1);

    feed(&w, false, 1000);
    n = 0;
    for (int i = 0; i < 3; i++) n += feed(&w, true, 100) + feed(&w, false, 500);
    check("three separate waves", n, 3);
    return s_failed;
}
