"""Optional ARM oracle: python validate_against_firmware.py /path/to/private/dryer-backup.bin.
Requires Unicorn 2.1.4 and the exact reference firmware hash. No device access.
The vendor image is deliberately not distributed.
"""
from pathlib import Path
import hashlib
import random
import struct
import sys
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC

sys.path.insert(0, str(Path(__file__).resolve().parent))
from haier_uart import encode, decode, make_key

FIRMWARE = Path(sys.argv[1]).read_bytes()
EXPECTED_SHA256 = '032592cc10e25f7d5b1a46915275e150ff6fc2c54e6497acd3e23b675816fa90'
if len(FIRMWARE) != 2097152 or hashlib.sha256(FIRMWARE).hexdigest() != EXPECTED_SHA256:
    raise ValueError('Oracle requires the exact verified 2 MiB original firmware backup')
CONTEXT, SOURCE, ALLOC, DEST, CONSUMED = 0x20020000, 0x20021000, 0x20022000, 0x20023000, 0x20024000
STACK, RETURN = 0x2000F000, 0x2001FFF0


def setup(key):
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    uc.mem_map(0x08100000, 0x100000)
    uc.mem_write(0x08100000, FIRMWARE[0x100000:])
    uc.mem_map(0x10000000, 0x20000)
    uc.mem_map(0x20000000, 0x30000)
    uc.mem_write(CONTEXT + 0x4A, b'\x01')
    uc.mem_write(CONTEXT + 0x25B, bytes([len(key or b'')]))
    uc.mem_write(0x1000DC18, key or b'\0')
    uc.reg_write(UC_ARM_REG_SP, STACK)
    uc.reg_write(UC_ARM_REG_LR, RETURN | 1)
    def hook(uc, address, size, _):
        if address == 0x0814A9BC:
            uc.reg_write(UC_ARM_REG_R0, ALLOC)
        elif address == 0x0814A9D6:
            dest, src, count = [uc.reg_read(r) for r in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)]
            uc.mem_write(dest, bytes(uc.mem_read(src, count)))
        elif address != 0x0814A9CC:
            if not (0x0815AB4C <= address < 0x0815AF08 or
                    0x0814FBE4 <= address < 0x0814FC08 or
                    0x081617FE <= address < 0x0816182A):
                raise RuntimeError(f'Unexpected execution address 0x{address:08X}')
            return
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
    uc.hook_add(UC_HOOK_CODE, hook)
    return uc


def arm_encode(command, payload, header, flags, crc, key):
    uc = setup(key)
    body = bytes([len(payload) + 8, flags]) + header + bytes([command]) + payload
    uc.mem_write(SOURCE, body)
    uc.mem_write(STACK, struct.pack('<II', int(key is not None), int(crc)))
    for r, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), (CONTEXT, SOURCE, len(body), DEST)):
        uc.reg_write(r, value)
    uc.emu_start(0x0815ADC9, RETURN, count=100000)
    assert uc.reg_read(UC_ARM_REG_PC) == RETURN
    return bytes(uc.mem_read(DEST, uc.reg_read(UC_ARM_REG_R0)))


def arm_decode(wire, key):
    uc = setup(key)
    uc.mem_write(SOURCE, wire)
    uc.mem_write(STACK, struct.pack('<II', CONSUMED, 0))
    for r, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), (CONTEXT, SOURCE, len(wire), DEST)):
        uc.reg_write(r, value)
    uc.emu_start(0x0815AB4D, RETURN, count=100000)
    assert uc.reg_read(UC_ARM_REG_PC) == RETURN
    length = uc.reg_read(UC_ARM_REG_R0)
    consumed = int.from_bytes(uc.mem_read(CONSUMED, 4), 'little')
    if length > 0x7FFFFFFF:
        raise ValueError('Firmware decoder rejected frame')
    return bytes(uc.mem_read(DEST, length)), consumed


def main():
    rng = random.Random(0x8710)
    count = 0
    cases = [(0x61, b'\x00\x07', b'\0'*5, 0, False, None),
             (0x64, b'\x01\x00\x03', b'\0'*5, 0, True, None),
             (0xF7, b'', b'\0'*5, 0, False, None),
             (2, b'\xff\x07', b'\0'*5, 0, False, make_key(0, 3))]
    for _ in range(180):
        payload = bytes(rng.choice([255, rng.randrange(256)]) for _ in range(rng.randrange(0, 100)))
        cases.append((rng.randrange(256), payload, rng.randbytes(5), rng.randrange(64),
                      bool(rng.randrange(2)), make_key(rng.randrange(255), rng.randrange(16)) if rng.randrange(2) else None))
    for command, payload, header, flags, crc, key in cases:
        args = dict(header=header, flags=flags, crc=crc, key=key)
        expected = encode(command, payload, **args)
        actual = arm_encode(command, payload, header, flags, crc, key)
        assert expected == actual, (command, payload.hex(), args, expected.hex(), actual.hex())
        decoded = decode(actual, key=key)
        raw, consumed = arm_decode(actual, key)
        assert consumed == len(actual), (consumed, len(actual))
        assert len(raw) == len(payload) + 11 and raw[3] == flags and raw[4:9] == header and raw[9] == command and raw[10:-1] == payload, raw.hex()
        assert decoded['command'] == command and decoded['payload'] == payload
        count += 1
    print(f'{count} independent ARM encoder comparisons and ARM decoder comparisons passed')
    for command, payload, header, flags, crc, key in cases[:4]:
        print('vector:', arm_encode(command, payload, header, flags, crc, key).hex(' '))


if __name__ == '__main__':
    main()
