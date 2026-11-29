"""Regenerate or verify the embedded phone-setup page; no network/device access."""
import argparse
import gzip
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1] / 'esphome/deployment_components/captive_portal'
source = (root / 'phone-setup.html').read_bytes()
header = root / 'captive_index.h'
if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--check', action='store_true')
    args = p.parse_args()
    if args.check:
        body = header.read_text().split('INDEX_GZ[] PROGMEM = {', 1)[1].split('};', 1)[0]
        packed = bytes(map(int, re.findall(r'\d+', body)))
        if gzip.decompress(packed) != source or packed[4:8] != bytes(4):
            raise ValueError('Embedded portal does not match HTML or has a nonzero timestamp')
        print('Embedded portal matches HTML; gzip timestamp is zero')
    else:
        packed = gzip.compress(source, compresslevel=9, mtime=0)
        body = '\n'.join('  ' + ','.join(map(str, packed[i:i+24])) + ',' for i in range(0, len(packed), 24))
        header.write_text('#pragma once\n#include <cstdint>\nnamespace esphome::captive_portal {\nstatic const uint8_t INDEX_GZ[] PROGMEM = {\n' + body + '\n};\n}\n')
