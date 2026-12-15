"""High-level commands, mirroring com.deep.smartruixin BleManager (f.c.c.b.b) in the APK."""
import json
import os
import random
import threading
import time

from .encoder import deli_pack_encode

# Key codes (class DLKeyCode, f.c.c.a.a) and what the app uses them for
KEY_PAIR = 0xB4        # args AA 66 55 (AA EE 55 for type 5 "天境燈"); not scrambled
KEY_UNPAIR = 0xB0      # "delete device"
KEY_ON = 0xB3
KEY_OFF = 0xB2
KEY_BRIGHTNESS = 0xB5  # args 00, value>>8, value&FF ; value 0..1000
KEY_CCT = 0xB7         # args 00, value>>8, value&FF ; value 0..1000
KEY_RGB = 0xCA         # args R, G, B (colour models)
BROADCAST_DEV = 0xFF   # dev_id used by the app's "all on / all off"


def flags_header(payload: bytes, flags: int) -> bytes:
    """Replace the native '02 01 01' Flags AD by what goes on air (Android sends 0x1A)."""
    return bytes([0x02, 0x01, flags]) + payload[3:]


class State:
    """Persistent config: the 'remote address' (4 bytes), lights and the rolling counter."""

    def __init__(self, path: str):
        self.path = path
        self.lock = threading.Lock()
        if os.path.exists(path):
            with open(path) as f:
                self.data = json.load(f)
        else:
            self.data = {'addr': os.urandom(4).hex(), 'pid': 0, 'flags': 0x1A,
                         'lights': {}}
            self.save()

    def save(self):
        tmp = self.path + '.tmp'
        with open(tmp, 'w') as f:
            json.dump(self.data, f, indent=2)
        os.replace(tmp, self.path)

    def next_pid(self) -> int:
        with self.lock:
            # the app increments before use and wraps 255 -> 0
            self.data['pid'] = (self.data.get('pid', 0) + 1) % 256
            self.save()
            return self.data['pid']


class Controller:
    def __init__(self, state: State, advertiser, repeats: int = 3, hold_s: float = 0.12):
        self.state = state
        self.adv = advertiser
        self.repeats = repeats
        self.hold_s = hold_s
        self.lock = threading.Lock()

    def packets(self, dev_id: int, key: int, args=(0, 0, 0)):
        addr = bytes.fromhex(self.state.data['addr'])
        pid = self.state.next_pid()
        rnd = int(time.time() * 1000) & 0xFFFFFFFF
        flags = self.state.data.get('flags', 0x1A)
        # the app always sends the "mode 0" and "mode 1" variant back to back
        return [flags_header(deli_pack_encode(m, addr, dev_id, pid, key, args, rnd), flags)
                for m in (0, 1)]

    def send(self, dev_id: int, key: int, args=(0, 0, 0)):
        with self.lock:
            self.adv.send(self.packets(dev_id, key, args), self.repeats, self.hold_s)

    # --- the app's actions -------------------------------------------------
    def on(self, dev_id):
        self.send(dev_id, KEY_ON)

    def off(self, dev_id):
        self.send(dev_id, KEY_OFF)

    def all_on(self):
        self.send(BROADCAST_DEV, KEY_ON)

    def all_off(self):
        self.send(BROADCAST_DEV, KEY_OFF)

    def brightness(self, dev_id, value_0_1000: int):
        v = max(0, min(1000, int(value_0_1000)))
        self.send(dev_id, KEY_BRIGHTNESS, (0, v >> 8, v & 0xFF))

    def cct(self, dev_id, value_0_1000: int):
        v = max(0, min(1000, int(value_0_1000)))
        self.send(dev_id, KEY_CCT, (0, v >> 8, v & 0xFF))

    def rgb(self, dev_id, r, g, b):
        self.send(dev_id, KEY_RGB, (r, g, b))

    def pair(self, dev_id, light_type: int = 0):
        self.send(dev_id, KEY_PAIR, (0xAA, 0xEE if light_type == 5 else 0x66, 0x55))

    def unpair(self, dev_id):
        self.send(dev_id, KEY_UNPAIR)
