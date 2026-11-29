#!/usr/bin/env python3
"""Receive-only UART capture. Disconnect adapter TX/DTR/RTS before use."""
import argparse
from datetime import datetime, timezone
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import select
import termios
import time


def capture(port, seconds, stem):
    paths = {ext: Path(str(stem) + '.' + ext) for ext in ('bin', 'txt', 'json')}
    if any(path.exists() for path in paths.values()):
        raise FileExistsError('Capture output already exists; choose a new stem.')
    started = datetime.now(timezone.utc).isoformat()
    total = 0
    status = 'completed'
    fd = os.open(port, os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        fcntl.ioctl(fd, termios.TIOCEXCL)
        attrs = termios.tcgetattr(fd)
        attrs[0] = attrs[1] = attrs[3] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[4] = attrs[5] = termios.B115200
        attrs[6][termios.VMIN] = 0
        attrs[6][termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSANOW, attrs)
        actual = termios.tcgetattr(fd)
        if actual[4:6] != [termios.B115200, termios.B115200]:
            raise RuntimeError('Driver did not accept 115200 baud.')
        with paths['bin'].open('xb', buffering=0) as raw:
            print(f'READY: {port}, 115200 8N1, no flow control; {seconds}s; {paths["bin"]}', flush=True)
            deadline = time.monotonic() + seconds
            try:
                while time.monotonic() < deadline:
                    ready, _, _ = select.select([fd], [], [], min(0.5, max(0, deadline - time.monotonic())))
                    if not ready:
                        continue
                    try:
                        data = os.read(fd, 65536)
                    except BlockingIOError:
                        continue
                    if not data:
                        status = 'serial_eof'
                        break
                    raw.write(data)
                    if total == 0:
                        print('Receiving bytes.', flush=True)
                    total += len(data)
            except KeyboardInterrupt:
                status = 'stopped'
            except OSError as exc:
                status = f'serial_error: {exc}'
    finally:
        os.close(fd)
    data = paths['bin'].read_bytes()
    paths['txt'].write_text(re.sub(r'[\r\n]+', '\n', data.decode('utf-8', errors='backslashreplace')))
    metadata = dict(port=port, baud=115200, framing='8N1', flow_control=False,
                    host_access='O_RDONLY', transmitted_bytes=0,
                    started_utc=started, ended_utc=datetime.now(timezone.utc).isoformat(),
                    status=status, bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
    paths['json'].write_text(json.dumps(metadata, indent=2) + '\n')
    print(json.dumps(metadata), flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--seconds', type=int, default=300)
    parser.add_argument('--stem', type=Path, required=True)
    args = parser.parse_args()
    if args.seconds <= 0:
        parser.error('--seconds must be positive')
    capture(args.port, args.seconds, args.stem)
