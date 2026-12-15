"""Command line tool.

  python3 -m rxlight.cli --state rx.json show
  python3 -m rxlight.cli --state rx.json set-addr a1b2c3d4          # use the phone app's address (example value)
  python3 -m rxlight.cli --state rx.json add living --dev-id 1 --type 0
  python3 -m rxlight.cli --state rx.json --backend print on living   # dry run, prints packets
  sudo python3 -m rxlight.cli --state rx.json on living              # really sends (hci0)
  ... off | brightness living 500 | cct living 300 | pair living | unpair living | all-on | all-off
"""
import argparse
import json

from .advertiser import make_advertiser
from .commands import Controller, State


def main():
    ap = argparse.ArgumentParser(prog='rxlight')
    ap.add_argument('--state', default='rxlight.json')
    ap.add_argument('--backend', choices=['hci', 'btmgmt', 'print'], default='hci')
    ap.add_argument('--hci', type=int, default=0, help='adapter index (hciN)')
    ap.add_argument('--repeats', type=int, default=3)
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('show')
    p = sub.add_parser('set-addr'); p.add_argument('addr', help='4 bytes hex, e.g. a1b2c3d4')
    p = sub.add_parser('add'); p.add_argument('name'); p.add_argument('--dev-id', type=int, required=True)
    p.add_argument('--type', type=int, default=0, help='0 照明燈,1 CWRGB七彩,2 CWRGB幻彩,3 調光風扇燈,4 幻彩風扇燈,5 天境燈')
    for c in ('on', 'off', 'pair', 'unpair'):
        sub.add_parser(c).add_argument('name')
    for c in ('brightness', 'cct'):
        p = sub.add_parser(c); p.add_argument('name'); p.add_argument('value', type=int, help='0..1000')
    p = sub.add_parser('rgb'); p.add_argument('name'); [p.add_argument(x, type=int) for x in 'rgb']
    sub.add_parser('all-on'); sub.add_parser('all-off')
    a = ap.parse_args()

    st = State(a.state)
    if a.cmd == 'show':
        print(json.dumps(st.data, indent=2, ensure_ascii=False)); return
    if a.cmd == 'set-addr':
        assert len(bytes.fromhex(a.addr)) == 4
        st.data['addr'] = a.addr.lower(); st.save(); return
    if a.cmd == 'add':
        st.data['lights'][a.name] = {'dev_id': a.dev_id, 'type': a.type}; st.save(); return

    ctl = Controller(st, make_advertiser(a.backend, a.hci), repeats=a.repeats)
    if a.cmd == 'all-on':
        ctl.all_on(); return
    if a.cmd == 'all-off':
        ctl.all_off(); return
    light = st.data['lights'][a.name]
    dev = light['dev_id']
    if a.cmd == 'on': ctl.on(dev)
    elif a.cmd == 'off': ctl.off(dev)
    elif a.cmd == 'brightness': ctl.brightness(dev, a.value)
    elif a.cmd == 'cct': ctl.cct(dev, a.value)
    elif a.cmd == 'rgb': ctl.rgb(dev, a.r, a.g, a.b)
    elif a.cmd == 'pair': ctl.pair(dev, light.get('type', 0))
    elif a.cmd == 'unpair': ctl.unpair(dev)


if __name__ == '__main__':
    main()
