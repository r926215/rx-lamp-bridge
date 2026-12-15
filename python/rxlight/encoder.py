"""Reference re-implementation of DELI_Pack_Encode from libmsglibrary.so
(rx_lightcontrol v2.5, package com.deep.smartmeicontrol)."""
SELFKEY1 = bytes.fromhex("1d041120987528460baf43acd6be898e".replace(" ", ""))
SELFKEY2 = bytes.fromhex("08d1110257898264b0fa34ca6ded98e8".replace(" ", ""))
PAIR_KEY = 0xB4

def _crc16_xmodem(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else (crc << 1)
            crc &= 0xFFFF
    return crc

def _idx(v: int) -> int:
    v &= 0xFF
    return (v & 0x0F) ^ (v >> 4)

def deli_pack_encode(mode, addr, dev_id, pid, key, args, rnd):
    """Returns the 31-byte raw advertising payload (Tx_Payload)."""
    K = SELFKEY1 if mode == 0 else SELFKEY2
    T = bytearray(31)
    T[0:5] = bytes([0x02, 0x01, 0x01, 0x1B, 0x03])
    T[5] = 0x48 if mode == 0 else 0x44
    T[6] = 0x46 if mode == 0 else 0x4C
    T[7], T[8] = 0x4B, 0x4A
    T[9] = 0xFF
    T[10] = (pid + 1) & 0xFF
    T[11] = pid & 0xFF
    T[12:16] = bytes(b & 0xFF for b in addr[:4])
    T[16] = key & 0xFF
    T[17] = dev_id & 0xFF
    T[18] = 0xFF
    T[19] = pid & 0xFF
    T[20:23] = bytes(b & 0xFF for b in args[:3])
    if (key & 0xFF) != PAIR_KEY:
        k = K[_idx(pid)]
        for i in range(18, 23):
            T[i] = ((T[i] ^ k) + K[i - 8]) & 0xFF
    crc = _crc16_xmodem(bytes(T[9:22]))
    T[23], T[24] = crc & 0xFF, crc >> 8
    k2 = K[_idx(pid + 1)]
    if mode == 0:
        for i in range(9, 25):
            T[i] = ((T[i] ^ k2) + K[(i - 3) & 0xF]) & 0xFF
        T[25:28] = bytes([0x10, 0x11, 0x12])
    else:
        for i in range(9, 25):
            T[i] = ((T[i] ^ k2) + K[i & 0xF]) & 0xFF
        T[25] = 0xAA
        T[26] = rnd & 0xFF
        T[27] = (rnd >> 8) & 0xFF
    T[28:31] = bytes([0x13, 0x14, 0x15])
    return bytes(T)
