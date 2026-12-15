// Host test: reads "mode addr(8hex) dev pid key args(6hex) rnd" lines, prints encoded
// packet hex and the decoded fields, so test/compare_with_python.py can check both ways.
#include <stdio.h>
#include <stdlib.h>
#include "../main/rx_protocol.h"

int main(void)
{
    unsigned mode, dev, pid, key, rnd; char ahex[16], ghex[16];
    while (scanf("%u %8s %u %u %u %6s %u", &mode, ahex, &dev, &pid, &key, ghex, &rnd) == 7) {
        uint8_t addr[4], args[3], pkt[RX_PKT_LEN];
        for (int i = 0; i < 4; i++) sscanf(ahex + 2 * i, "%2hhx", &addr[i]);
        for (int i = 0; i < 3; i++) sscanf(ghex + 2 * i, "%2hhx", &args[i]);
        rx_encode(mode, addr, dev, pid, key, args, rnd, 0x01, pkt);
        for (int i = 0; i < RX_PKT_LEN; i++) printf("%02x", pkt[i]);
        rx_cmd_t c;
        if (rx_decode(pkt, &c))
            printf(" %u %02x%02x%02x%02x %u %u %u %02x%02x%02x\n", c.mode, c.addr[0], c.addr[1],
                   c.addr[2], c.addr[3], c.dev_id, c.pid, c.key, c.args[0], c.args[1], c.args[2]);
        else
            printf(" DECODE_FAIL\n");
    }
    return 0;
}
