"""Decode a captured advertisement back into (addr, dev_id, key, args).

Usage:  python3 -m rxlight.decode 02.01.1A.1B.03.48.46.4B.4A.E4.62....
Accepts dotted, spaced or plain hex; 31 bytes (with flags) or 28/26 bytes.
"""
import sys
from .encoder import SELFKEY1, SELFKEY2, _crc16_xmodem, _idx, PAIR_KEY


def _norm(s: str) -> bytes:
    b = bytes.fromhex(s.replace('.', '').replace(':', '').replace(' ', ''))
    if len(b) == 26:
        b = bytes([0x02, 0x01, 0x1A, 0x1B, 0x03]) + b
    elif len(b) == 28:
        b = bytes([0x02, 0x01, 0x1A]) + b
    if len(b) != 31 or b[3:5] != b'\x1b\x03' or b[7:9] != b'\x4b\x4a':
        raise ValueError('not an rx_lightcontrol advertisement')
    return b


def decode(raw: bytes):
    T = bytearray(raw)
    mode = 0 if T[5] == 0x48 else 1
    K = SELFKEY1 if mode == 0 else SELFKEY2
    for k2 in range(256):
        U = bytearray(T)
        for i in range(9, 25):
            U[i] = ((T[i] - K[((i - 3) if mode == 0 else i) & 0xF]) & 0xFF) ^ k2
        if U[9] != 0xFF or U[10] != (U[11] + 1) & 0xFF or K[_idx(U[11] + 1)] != k2:
            continue
        if _crc16_xmodem(bytes(U[9:22])) != (U[23] | (U[24] << 8)):
            continue
        pid, key = U[11], U[16]
        a = bytearray(U[18:23])
        if key != PAIR_KEY:
            k = K[_idx(pid)]
            for i in range(18, 23):
                a[i - 18] = ((U[i] - K[i - 8]) & 0xFF) ^ k
        return {
            'mode': mode, 'pid': pid, 'addr': U[12:16].hex(), 'key': f'0x{key:02X}',
            'dev_id': U[17], 'args': a[2:5].hex(),
            'rand16': (T[26] | (T[27] << 8)) if mode == 1 else None,
        }
    return None


if __name__ == '__main__':
    for arg in sys.argv[1:]:
        try:
            print(arg, '->', decode(_norm(arg)))
        except ValueError as e:
            print(arg, '->', e)
