"""Read two full flash copies and physical/logical eFuse; never write flash/eFuse."""
import argparse
from datetime import datetime, timezone
import json
import logging
import os
from pathlib import Path
import time
from install import FLASH_SIZE, require, sha
from patch_ltchiptool import verify_patches


def private_write(path, data):
    with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'wb') as f:
        f.write(data); f.flush(); os.fsync(f.fileno())

def metadata(path):
    data = path.read_bytes()
    return dict(file=path.name, bytes=len(data), sha256=sha(data))

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--output', type=Path, required=True, help='New private directory; never overwritten')
    args = parser.parse_args()
    verify_patches()
    from ltchiptool.soc.ambz.util.ambztool import AmbZTool
    from ltchiptool.soc.ambz.util.ambzcode import AmbZCode
    from ltchiptool.soc.amb.efuse import efuse_physical_to_logical
    from ltchiptool.util.logging import LoggingHandler
    args.output.mkdir(mode=0o700, parents=True, exist_ok=False)
    report = dict(started_at=datetime.now(timezone.utc).isoformat(), backups=[], efuse_backups=[],
                  flash_write_or_erase_performed=False, efuse_programming_performed=False,
                  temporary_ram_helpers_used=True, byte_for_byte_match=False)
    LoggingHandler.get().level = logging.INFO
    amb = None
    try:
        amb = AmbZTool(args.port, baudrate=1500000, read_timeout=1., link_timeout=10., retry_count=3)
        amb.link(); amb.change_baudrate(115200)
        ident = amb.ram_boot_read(AmbZCode.read_chip_id(offset=0) + AmbZCode.read_flash_id(offset=1)
                                 + AmbZCode.print_data(length=4))
        require(ident == bytes.fromhex('ffc84015'), 'Unknown chip/flash geometry; stop and investigate')
        report.update(chip_id='ff', flash_jedec_id='c84015', flash_size_bytes=FLASH_SIZE, transfer_baud=115200)
        efuse = amb.ram_boot_read(AmbZCode.read_efuse_raw(offset=0) + AmbZCode.read_efuse_logical_map(offset=256)
                                 + AmbZCode.print_data(length=768))
        require(len(efuse) == 768 and efuse_physical_to_logical(efuse[:256]) == efuse[256:], 'eFuse read mismatch')
        for name, data in [('efuse-physical.bin', efuse[:256]), ('efuse-logical.bin', efuse[256:])]:
            private_write(args.output / name, data)
            report['efuse_backups'].append(metadata(args.output / name))
        for number in (1, 2):
            path = args.output / f'factory-flash-read{number}.bin'
            count = 0; started = time.monotonic()
            with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'wb') as f:
                for block in amb.flash_read(offset=0, length=FLASH_SIZE, hash_check=True):
                    f.write(block); count += len(block)
                    if count % 0x40000 == 0: print(f'Read {number}: {count}/{FLASH_SIZE}', flush=True)
                f.flush(); os.fsync(f.fileno())
            require(count == FLASH_SIZE, 'Incomplete flash backup')
            report['backups'].append(dict(**metadata(path), chip_hash_verified=True,
                                         elapsed_seconds=round(time.monotonic() - started, 2)))
        require((args.output / 'factory-flash-read1.bin').read_bytes() ==
                (args.output / 'factory-flash-read2.bin').read_bytes(), 'Two flash reads differ')
        report['byte_for_byte_match'] = True
        report['completed_at'] = datetime.now(timezone.utc).isoformat()
        print('Two identical verified flash copies saved. Keep this folder private and copy it elsewhere.')
    except BaseException as error:
        report['error'] = str(error)
        raise
    finally:
        if amb is not None: amb.close()
        private_write(args.output / 'backup-manifest.json', (json.dumps(report, indent=2) + '\n').encode())

if __name__ == '__main__':
    main()
