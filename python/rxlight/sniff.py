"""Listen for the phone app's advertisements and decode them (read-only, sends nothing
unless --scan is given, which only turns on passive LE scanning).

  sudo python3 -m rxlight.sniff            # and run `bluetoothctl scan on` in another shell
  sudo python3 -m rxlight.sniff --scan     # starts passive scanning itself (legacy HCI cmds)

Then press ON/OFF in the phone app near the server. You get the app's 4-byte address
and the light's dev_id, which `rxlight.cli set-addr` / `add` need.
"""
import argparse
import socket
import struct

from .decode import decode

MAGIC = (b'\x48\x46\x4b\x4a', b'\x44\x4c\x4b\x4a')


def ad_find_uuid16_list(data: bytes):
    i = 0
    while i + 1 < len(data):
        ln = data[i]
        if ln == 0:
            break
        if data[i + 1] == 0x03 and ln - 1 == 26:
            return data[i + 2:i + 2 + 26]
        i += ln + 1
    return None


def reports(pkt: bytes):
    """Yield (mac, rssi, adv_data) from an HCI LE Meta event."""
    if len(pkt) < 4 or pkt[0] != 0x04 or pkt[1] != 0x3E:
        return
    sub, p = pkt[3], pkt[4:]
    if sub == 0x02:  # legacy advertising report
        n, o = p[0], 1
        for _ in range(n):
            mac = p[o + 2:o + 8][::-1].hex(':')
            dl = p[o + 8]
            data = p[o + 9:o + 9 + dl]
            rssi = struct.unpack_from('b', p, o + 9 + dl)[0]
            o += 10 + dl
            yield mac, rssi, data
    elif sub == 0x0D:  # extended advertising report
        n, o = p[0], 1
        for _ in range(n):
            mac = p[o + 3:o + 9][::-1].hex(':')
            rssi = struct.unpack_from('b', p, o + 13)[0]
            dl = p[o + 23]
            data = p[o + 24:o + 24 + dl]
            o += 24 + dl
            yield mac, rssi, data


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--hci', type=int, default=0)
    ap.add_argument('--scan', action='store_true')
    a = ap.parse_args()
    s = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_RAW, socket.BTPROTO_HCI)
    s.bind((a.hci,))
    s.setsockopt(socket.SOL_HCI, socket.HCI_FILTER, struct.pack('<IIIH', 1 << 4, 0, 1 << (0x3E - 32), 0))
    if a.scan:
        def cmd(ocf, params):
            s.send(struct.pack('<BHB', 1, (0x08 << 10) | ocf, len(params)) + params)
        cmd(0x000B, struct.pack('<BHHBB', 0x00, 0x0030, 0x0030, 0x00, 0x00))  # passive
        cmd(0x000C, bytes([1, 0]))  # enable, no duplicate filtering
    seen = set()
    print('listening... press buttons in the phone app')
    try:
        while True:
            pkt = s.recv(300)
            for mac, rssi, data in reports(pkt):
                u = ad_find_uuid16_list(data)
                if not u or u[:4] not in MAGIC or u in seen:
                    continue
                seen.add(u)
                raw = bytes([0x02, 0x01, 0x1A, 0x1B, 0x03]) + u
                print(f'{mac} rssi={rssi}  {u.hex(" ")}\n   -> {decode(raw)}')
    except KeyboardInterrupt:
        pass
    finally:
        if a.scan:
            s.send(struct.pack('<BHB', 1, (0x08 << 10) | 0x000C, 2) + bytes([0, 0]))


if __name__ == '__main__':
    main()
