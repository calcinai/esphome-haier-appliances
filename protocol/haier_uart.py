"""Offline Haier E++ frame codec recovered from this module's firmware.

No serial access. encode() returns bytes only. Evidence in transport-findings.txt.
"""

XOR_TABLE = bytes.fromhex(
    "b41c8471d911cc6f3a38f5c48ab23fb7d91813b30b36f8d30b30db3d190bf9c48bd1"
    "a5e511e5c4586b881ead5efecf35c1dd2f0c07c9231025e9c23ad7a289a2e172f1"
    "26c6bff445bff19ba66f7ed7ccc6ca5d07dd9ee9894df9015f01df94921d4ef6356f"
    "310c0a53cc44b22c4ca25a7fa96ca17b8ecaf4c87c1999c938bf92d4cec11466d9f"
    "ae60e29b1626440fa8df8f8af7f909656a42aa51bc44a364344e03331e4382237a9f6"
    "33ebcd6289271045c4f7067cc18f79f69118d8c5f4b47017f06da56ac44d58790e46"
    "bd5eac31f6e5d5ae0b5e09968d0cada5a7b7dda0c25c85323fdcbfc5ca1baf676b1"
    "2e9497fa67b7cfcb31220f85b6a370d4ea9918d"
)


def make_key(seed, length):
    if not 0 <= seed <= 255 or not 0 <= length <= 15:
        raise ValueError("Expected seed 0..255 and key length 0..15")
    return bytes(XOR_TABLE[(seed + i) & 255] for i in range(length))


def crc16_arc(data):
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xA001 if crc & 1 else 0)
    return crc


def stuff(data):
    return bytes(data).replace(b"\xff", b"\xff\x55")


def xor_bytes(data, key):
    return bytes(b ^ key[i % len(key)] for i, b in enumerate(data)) if key else bytes(data)


def encode(command, payload=b"", *, header=b"\0" * 5, flags=0, crc=False, key=None):
    """Return one frame; key=None disables XOR, key=b'' selects XOR with a zero-length key."""
    if len(header) != 5 or len(payload) > 246 or not 0 <= flags < 64:
        raise ValueError("Expected 5 header bytes, <=246 payload bytes and flags 0..63")
    flags |= (0x40 if crc else 0) | (0x80 if key is not None else 0)
    plain = bytes([8 + len(payload), flags]) + header + bytes([command]) + bytes(payload)
    wire_body = plain if key is None else plain[:7] + xor_bytes(plain[7:], key)
    checksum = sum(stuff(plain) if key is None else plain) & 255
    wire = b"\xff\xff" + stuff(wire_body + bytes([checksum]))
    if crc:
        wire += stuff(crc16_arc(plain).to_bytes(2, "big"))
    if len(wire) > 255:
        raise ValueError("Frame exceeds the firmware's 8-bit encoded-length limit")
    return wire


def decode(wire, *, key=None):
    """Decode exactly one complete frame, rejecting malformed input and bad checksums."""
    if not wire.startswith(b"\xff\xff"):
        raise ValueError("Missing FF FF sync")
    decoded = bytearray()
    i = 2
    while i < len(wire):
        byte = wire[i]
        decoded.append(byte)
        i += 1
        if byte == 255:
            if i == len(wire) or wire[i] != 0x55:
                raise ValueError("Missing 55 escape after FF")
            i += 1
    if len(decoded) < 9 or not 8 <= decoded[0] < 255:
        raise ValueError("Truncated or invalid frame")
    length, flags = decoded[:2]
    if len(decoded) != length + 1 + (2 if flags & 0x40 else 0):
        raise ValueError("Frame length does not match header")
    plain = bytes(decoded[:length])
    if flags & 0x80:
        if key is None:
            raise ValueError("XOR frame requires the negotiated key")
        plain = plain[:7] + xor_bytes(plain[7:], key)
    checksum = sum(plain if flags & 0x80 else stuff(plain)) & 255
    if checksum != decoded[length]:
        raise ValueError("Additive checksum mismatch")
    if flags & 0x40 and crc16_arc(plain) != int.from_bytes(decoded[-2:], "big"):
        raise ValueError("CRC16/ARC mismatch")
    return {"length": length, "flags": flags, "header": plain[2:7],
            "command": plain[7], "payload": plain[8:], "checksum": checksum}


class FrameStream:
    """Split arbitrarily chunked captured bytes into frames; decode() validates each one.

    Invalid sync/escapes are skipped. Encrypted frames can be extracted without a key.
    """

    def __init__(self):
        self.buffer = bytearray()
        self.skipped_bytes = 0
        self.invalid_prefixes = 0

    def feed(self, chunk):
        self.buffer.extend(chunk)
        frames = []
        while True:
            start = self.buffer.find(b"\xff\xff")
            if start < 0:
                self.skipped_bytes += len(self.buffer) - int(self.buffer.endswith(b"\xff"))
                self.buffer[:] = b"\xff" if self.buffer.endswith(b"\xff") else b""
                return frames
            self.skipped_bytes += start
            del self.buffer[:start]
            logical = bytearray()
            needed = None
            i = 2
            while True:
                if i >= len(self.buffer):
                    return frames
                byte = self.buffer[i]
                if byte == 255:
                    if i + 1 >= len(self.buffer):
                        return frames
                    if self.buffer[i + 1] != 0x55:
                        self.skipped_bytes += 1
                        self.invalid_prefixes += 1
                        del self.buffer[:1]
                        break
                    i += 1
                i += 1
                logical.append(byte)
                if len(logical) == 1 and not 8 <= byte < 255:
                    self.skipped_bytes += 1
                    self.invalid_prefixes += 1
                    del self.buffer[:1]
                    break
                if len(logical) == 2:
                    needed = logical[0] + 1 + (2 if byte & 0x40 else 0)
                if len(logical) == needed:
                    frames.append(bytes(self.buffer[:i]))
                    del self.buffer[:i]
                    break


if __name__ == "__main__":
    import argparse
    import json
    from pathlib import Path
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hex_frame", nargs="?", help="Captured frame(s) as hexadecimal")
    files = parser.add_mutually_exclusive_group()
    files.add_argument("--binary", type=Path, help="Read a raw binary capture")
    files.add_argument("--hex-file", type=Path, help="Read hex bytes separated by whitespace")
    parser.add_argument("--direction", default="unspecified", help="Label, e.g. module_to_washer or washer_to_module")
    parser.add_argument("--seed", type=lambda x: int(x, 0))
    parser.add_argument("--key-length", type=int)
    parser.add_argument("--track-keys", action="store_true", help="Apply valid command 64 key announcements to following frames in this capture")
    args = parser.parse_args()
    if sum(x is not None for x in (args.hex_frame, args.binary, args.hex_file)) != 1:
        parser.error("Supply hex bytes, --binary FILE, or --hex-file FILE")
    if (args.seed is None) != (args.key_length is None):
        parser.error("--seed and --key-length are required together")
    try:
        key = None if args.seed is None else make_key(args.seed, args.key_length)
        capture = args.binary.read_bytes() if args.binary else bytes.fromhex(args.hex_file.read_text() if args.hex_file else args.hex_frame)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    stream = FrameStream()
    frames = stream.feed(capture)
    errors = 0
    for index, wire in enumerate(frames):
        result = {"index": index, "direction": args.direction, "wire": wire.hex()}
        try:
            frame = decode(wire, key=key)
            result.update(frame)
            if args.track_keys and frame["command"] == 0x64:
                payload = frame["payload"]
                if len(payload) == 3 and payload[0] == 1:
                    key = make_key(payload[1], payload[2])
                    result["key_update"] = {"seed": payload[1], "length": payload[2]}
                elif payload == b"\0":
                    key = None
                    result["key_update"] = "disabled"
        except ValueError as error:
            result["error"] = str(error)
            errors += 1
        print(json.dumps({k: v.hex() if isinstance(v, bytes) else v for k, v in result.items()}))
    summary = {"frames": len(frames), "errors": errors, "skipped_bytes": stream.skipped_bytes,
               "invalid_prefixes": stream.invalid_prefixes, "incomplete_bytes": bytes(stream.buffer).hex()}
    print(json.dumps({"capture_summary": summary}))
    raise SystemExit(int(bool(errors or stream.skipped_bytes or stream.buffer)))
