"""Send raw BLE advertisements from a Linux host.

Two backends:
  HciAdvertiser     raw HCI socket (like `hcitool cmd`), needs root or CAP_NET_RAW.
                    Fast and exact, but can clash with BlueZ if something else
                    is using *extended* advertising on the same controller.
  BtmgmtAdvertiser  goes through BlueZ (`btmgmt add-adv`), slower but polite.
"""
import socket
import struct
import subprocess
import time

OGF_LE = 0x08
OCF_SET_ADV_PARAMS = 0x0006
OCF_SET_ADV_DATA = 0x0008
OCF_SET_ADV_ENABLE = 0x000A


class HciError(RuntimeError):
    pass


class HciAdvertiser:
    def __init__(self, dev_id: int = 0, interval_ms: float = 20.0, adv_type: int = 0x00):
        self.dev_id = dev_id
        self.interval = max(0x20, int(interval_ms / 0.625))  # 0x20 = 20 ms
        self.adv_type = adv_type  # 0x00 ADV_IND (what the app uses), 0x03 ADV_NONCONN_IND
        self.sock = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_RAW, socket.BTPROTO_HCI)
        self.sock.bind((dev_id,))
        # struct hci_ufilter: type_mask, event_mask[2], opcode -> only events 0x0E/0x0F
        flt = struct.pack('<IIIH', 1 << 0x04, (1 << 0x0E) | (1 << 0x0F), 0, 0)
        self.sock.setsockopt(socket.SOL_HCI, socket.HCI_FILTER, flt)
        self.sock.settimeout(2.0)

    def _cmd(self, ocf: int, params: bytes) -> None:
        opcode = (OGF_LE << 10) | ocf
        self.sock.send(struct.pack('<BHB', 0x01, opcode, len(params)) + params)
        deadline = time.monotonic() + 2.0
        while time.monotonic() < deadline:
            pkt = self.sock.recv(260)
            if len(pkt) < 4 or pkt[0] != 0x04:
                continue
            evt = pkt[1]
            if evt == 0x0E and struct.unpack_from('<H', pkt, 4)[0] == opcode:
                status = pkt[6]
            elif evt == 0x0F and struct.unpack_from('<H', pkt, 5)[0] == opcode:
                status = pkt[3]
            else:
                continue
            if status:
                raise HciError(f'HCI LE cmd 0x{ocf:04X} failed, status 0x{status:02X}'
                               + (' (Command Disallowed: BlueZ may be using extended advertising;'
                                  ' try --backend btmgmt)' if status == 0x0C else ''))
            return
        raise HciError(f'HCI LE cmd 0x{ocf:04X}: no reply')

    def _enable(self, on: bool) -> None:
        try:
            self._cmd(OCF_SET_ADV_ENABLE, bytes([1 if on else 0]))
        except HciError:
            if on:
                raise  # disabling an already-disabled advertiser may fail harmlessly

    def send(self, packets, repeats: int = 3, hold_s: float = 0.12) -> None:
        """packets: list of 31-byte advertising payloads (AD structures, flags included)."""
        self._enable(False)
        params = struct.pack('<HHBBB6sBB', self.interval, self.interval, self.adv_type,
                             0x00, 0x00, b'\x00' * 6, 0x07, 0x00)
        self._cmd(OCF_SET_ADV_PARAMS, params)
        try:
            first = True
            for _ in range(repeats):
                for p in packets:
                    assert len(p) <= 31
                    self._cmd(OCF_SET_ADV_DATA, bytes([len(p)]) + p.ljust(31, b'\x00'))
                    if first:
                        self._enable(True)
                        first = False
                    time.sleep(hold_s)
        finally:
            self._enable(False)

    def close(self):
        self.sock.close()


class BtmgmtAdvertiser:
    """Uses BlueZ's management API through the `btmgmt` tool (package bluez)."""

    def __init__(self, dev_id: int = 0, instance: int = 9):
        self.idx = str(dev_id)
        self.instance = str(instance)

    def _run(self, *args):
        subprocess.run(['btmgmt', '--index', self.idx, *args], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def send(self, packets, repeats: int = 3, hold_s: float = 0.15) -> None:
        try:
            for _ in range(repeats):
                for p in packets:
                    # strip our own Flags AD (02 01 xx); -g makes the kernel add flags
                    data = p[3:] if p[:2] == b'\x02\x01' else p
                    self._run('add-adv', '-g', '-c', '-d', data.hex(), self.instance)
                    time.sleep(hold_s)
        finally:
            try:
                self._run('rm-adv', self.instance)
            except subprocess.CalledProcessError:
                pass

    def close(self):
        pass


class PrintAdvertiser:
    """Dry run: prints the packets instead of sending them."""

    def send(self, packets, repeats: int = 3, hold_s: float = 0.12) -> None:
        for p in packets:
            print('ADV', p.hex(' '))

    def close(self):
        pass


def make_advertiser(backend: str, dev_id: int = 0):
    if backend == 'hci':
        return HciAdvertiser(dev_id)
    if backend == 'btmgmt':
        return BtmgmtAdvertiser(dev_id)
    if backend == 'print':
        return PrintAdvertiser()
    raise ValueError(backend)
