"""Restore your own two-copy factory backup; dry-run unless --execute is supplied.
Bootloader/calibration must already match. eFuse is only read for identity.
"""
import argparse
from io import BytesIO
from pathlib import Path
from install import Audit, FLASH_SIZE, load_backup, md5, require, sha
from patch_ltchiptool import verify_patches


def restore(stock, physical, port, audit):
    from ltchiptool.soc.ambz.util.ambztool import AmbZTool
    from ltchiptool.soc.ambz.util.ambzcode import AmbZCode
    amb = AmbZTool(port, baudrate=1500000, read_timeout=1., link_timeout=10., retry_count=3)
    try:
        amb.link(); amb.change_baudrate(115200)
        ident = amb.ram_boot_read(AmbZCode.read_chip_id(offset=0) + AmbZCode.read_flash_id(offset=1)
                                 + AmbZCode.print_data(length=4))
        require(ident == bytes.fromhex('ffc84015'), 'Unexpected chip/flash')
        live = amb.ram_boot_read(AmbZCode.read_efuse_raw(offset=0) + AmbZCode.print_data(length=256))
        require(live == physical, 'Backup belongs to a different physical module')
        prefix = b''.join(amb.flash_read(offset=0, length=0xB000, hash_check=True))
        require(prefix[:0x9000] == stock[:0x9000] and prefix[0xA000:] == stock[0xA000:0xB000],
                'Bootloader/calibration differ; manual recovery investigation required')
        # Restore all application/preferences bytes before selecting the stock boot slot.
        for offset, data, label in ((0xB000, stock[0xB000:], 'applications_and_preferences'),
                                    (0x9000, stock[0x9000:0xA000], 'system')):
            audit.record('restore_write_started', region=label, offset=offset, length=len(data), partial_write_possible=True)
            amb.memory_write(0x08000000 | offset, BytesIO(data))
            actual = b''.join(amb.flash_read(offset=offset, length=len(data), hash_check=True))
            require(actual == data, 'Restore readback failed; leave in ROM')
            audit.record('restore_region_verified', region=label, sha256=sha(actual))
        digest = amb.ram_boot_read(AmbZCode.read_data_md5(address=0x08000000, length=FLASH_SIZE)
                                  + AmbZCode.print_data(length=16))
        require(digest.hex() == md5(stock), 'Whole-flash restore verification failed')
        audit.record('factory_restore_verified_left_in_rom', sha256=sha(stock))
    except BaseException as error:
        audit.record('aborted', error=str(error), automatic_retry=False)
        raise
    finally:
        amb.close()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--backup', type=Path, required=True)
    p.add_argument('--execute', action='store_true')
    p.add_argument('--port')
    p.add_argument('--log', type=Path)
    a = p.parse_args()
    stock, physical = load_backup(a.backup)
    print(f'Restore plan: {sha(stock)}; writes 0xB000..0x200000, then 0x9000..0xA000; erases saved ESPHome settings.')
    if not a.execute: return
    require(a.port and a.log, '--execute requires --port and a fresh --log path')
    verify_patches()
    audit = Audit(a.log)
    try: restore(stock, physical, a.port, audit)
    finally: audit.file.close()

if __name__ == '__main__': main()
