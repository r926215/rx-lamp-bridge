"""Compare the C port (test/host_test) with rx-light/rxlight/encoder.py.
Usage: python3 -I test/compare_with_python.py <path to the python/ folder> <path to host_test binary>
"""
import random, subprocess, sys
sys.path.insert(0, sys.argv[1])
from rxlight.encoder import deli_pack_encode

rng = random.Random(7)
cases = []
for _ in range(5000):
    key = rng.choice([0xB4, 0xB3, 0xB2, 0xB0, 0xB5, 0xB7, 0xCA, rng.randrange(256)])
    cases.append((rng.randrange(2), bytes(rng.randrange(256) for _ in range(4)), rng.randrange(256),
                  rng.randrange(256), key, bytes(rng.randrange(256) for _ in range(3)), rng.randrange(2**32)))
inp = ''.join(f'{m} {a.hex()} {d} {p} {k} {g.hex()} {r}\n' for m, a, d, p, k, g, r in cases)
out = subprocess.run([sys.argv[2]], input=inp, capture_output=True, text=True, check=True).stdout.splitlines()
if len(out) != len(cases):
    sys.exit(f'expected {len(cases)} lines from host_test, got {len(out)}')
bad = 0
for c, line in zip(cases, out):
    m, a, d, p, k, g, r = c
    pkt, *dec = line.split(' ')
    if bytes.fromhex(pkt) != deli_pack_encode(m, a, d, p, k, g, r):
        bad += 1; print('ENC MISMATCH', c); continue
    if dec != [str(m), a.hex(), str(d), str(p), str(k), g.hex()]:
        bad += 1; print('DEC MISMATCH', c, dec)
print(f'{len(cases) - bad}/{len(cases)} cases match (encode + decode round trip)')
sys.exit(1 if bad else 0)
