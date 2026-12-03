"""Fault-injected installer/restore tests; synthetic factory flash, no device access."""
from io import BytesIO
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import Mock, patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import install
import restore
from ltchiptool.soc.ambz.util.ambztool import AmbZTool

ROOT = Path(__file__).resolve().parents[1]

class InstallTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.uf2 = (ROOT / 'firmware/v3.14/fpa-appliance-v3.14.uf2').read_bytes()
        data = bytearray(b'\xff' * install.FLASH_SIZE)
        data[:0x9000] = b'T' * 0x9000
        data[0x9000:0x9008] = struct.pack('<II', 0x08105000, 0xFFFFFFFE)
        data[0xA000:0xB000] = b'C' * 0x1000
        cls.stock = bytes(data)
        cls.identity = bytes(range(256))

    def setUp(self):
        self.fingerprint = patch.object(install, 'BOOTLOADER_SHA256', install.sha(self.stock[:0x9000]))
        self.fingerprint.start(); self.addCleanup(self.fingerprint.stop)
        self.plan = self.make_plan()

    def make_plan(self, uf2=None, stock=None, digest=None):
        uf2 = self.uf2 if uf2 is None else uf2
        stock = self.stock if stock is None else stock
        return install.create_plan(uf2, digest or install.sha(uf2), stock, stock_sha=install.sha(stock))

    def test_offline_plan_and_protected_ranges(self):
        with patch('serial.Serial', side_effect=AssertionError('Opened a real serial port')):
            plan = self.make_plan()
        end = plan.summary['application_write_end_exclusive']
        self.assertEqual(plan.final_overlay[:0x9000], self.stock[:0x9000])
        self.assertEqual(plan.final_overlay[0x9008:0xB000], self.stock[0x9008:0xB000])
        self.assertEqual(plan.final_overlay[end:], self.stock[end:])
        self.assertEqual(plan.summary['omitted_initialized_ram_zero_bytes_restored'], 0)
        self.assertEqual(plan.system[:8], struct.pack('<II', 0x080D0000, 0xFFFFFFFF))

    def test_wrong_image_or_hardware_rejected(self):
        bad_board = self.uf2.replace(b'generic-rtl8710bn-2mb-788k', b'generic-rtl8710bn-2mb-468k')
        for kwargs in ({'digest': '0'*64}, {'uf2': bad_board}, {'stock': self.stock[:-1]},
                       {'stock': b'X' + self.stock[1:]}):
            with self.subTest(kwargs=list(kwargs)), self.assertRaises((ValueError, RuntimeError)):
                self.make_plan(**kwargs)
        for offset in (0x9000, 0x195000):
            data = bytearray(self.stock); data[offset] ^= 1
            with self.assertRaises(ValueError): self.make_plan(stock=bytes(data))

    def test_truncated_ram_and_invalid_ranges_rejected(self):
        for address in (1, 0xC5000, 0xFFFFFFFF):
            data = bytearray(self.uf2); struct.pack_into('<I', data, 512+12, address)
            with self.assertRaises(ValueError): self.make_plan(uf2=bytes(data))
        data = bytearray(self.uf2); struct.pack_into('<I', data, 512+32+8, 0xFFFFFFFC)
        with self.assertRaises(ValueError): self.make_plan(uf2=bytes(data))

    def fake(self, fail=None):
        amb = Mock(spec=AmbZTool)
        ram_results = [self.identity, bytes.fromhex('ffc84015') + bytes.fromhex(install.md5(self.stock)), b'\x00',
                       bytes.fromhex(install.md5(self.plan.app_overlay)), bytes.fromhex(install.md5(self.plan.final_overlay))]
        if fail == 'identity': ram_results[0] = bytes(256)
        if fail == 'live_flash': ram_results[1] = bytes.fromhex('ffc84015') + bytes(16)
        if fail == 'blank_efuse': ram_results[2] = b'\xff'
        if fail == 'overlay': ram_results[3] = bytes(16)
        amb.ram_boot_read.side_effect = ram_results
        def read(offset, length, hash_check):
            data = self.plan.application if offset == install.APP_START else self.plan.system
            return iter([b'bad' if fail == 'readback' and offset == install.APP_START else data])
        amb.flash_read.side_effect = read
        return amb

    def execute_fake(self, amb):
        with patch('ltchiptool.soc.ambz.util.ambztool.AmbZTool', return_value=amb), patch.object(install.time, 'sleep'):
            install.execute(self.plan, 'FAKE', Mock(), self.identity)

    def test_application_verified_before_selector(self):
        amb = self.fake(); self.execute_fake(amb)
        writes = amb.memory_write.call_args_list
        self.assertEqual([x.args[0] for x in writes], [0x0800B000, 0x08009000])
        events = [x[0] for x in amb.method_calls]
        first, second = [i for i,x in enumerate(events) if x == 'memory_write']
        self.assertIn('flash_read', events[first+1:second])
        self.assertIn('ram_boot_read', events[first+1:second])
        amb.close.assert_called_once()

    def test_failed_preflight_never_writes(self):
        for reason in ('identity', 'live_flash', 'blank_efuse'):
            with self.subTest(reason=reason):
                amb = self.fake(reason)
                with self.assertRaises(ValueError): self.execute_fake(amb)
                amb.memory_write.assert_not_called(); amb.close.assert_called_once()

    def test_failed_application_verification_never_selects_it(self):
        for reason in ('readback', 'overlay'):
            amb = self.fake(reason)
            with self.assertRaises(ValueError): self.execute_fake(amb)
            self.assertEqual(amb.memory_write.call_count, 1)
            self.assertEqual(amb.memory_write.call_args.args[0], 0x0800B000)

    def test_write_exception_is_not_retried(self):
        amb = self.fake(); amb.memory_write.side_effect = TimeoutError('lost transfer')
        with self.assertRaises(TimeoutError): self.execute_fake(amb)
        amb.memory_write.assert_called_once(); amb.close.assert_called_once()

    def test_restore_protects_identity_and_bootloader(self):
        for bad in ('identity', 'bootloader', 'readback', None):
            amb = Mock(spec=AmbZTool)
            amb.ram_boot_read.side_effect = [bytes.fromhex('ffc84015'), bytes(256) if bad == 'identity' else self.identity,
                                            bytes.fromhex(install.md5(self.stock))]
            prefix = b'!' + self.stock[1:0xB000] if bad == 'bootloader' else self.stock[:0xB000]
            amb.flash_read.side_effect = [iter([prefix]), iter([b'bad' if bad == 'readback' else self.stock[0xB000:]]),
                                         iter([self.stock[0x9000:0xA000]])]
            with patch('ltchiptool.soc.ambz.util.ambztool.AmbZTool', return_value=amb):
                if bad:
                    with self.assertRaises(ValueError): restore.restore(self.stock, self.identity, 'FAKE', Mock())
                else: restore.restore(self.stock, self.identity, 'FAKE', Mock())
            expected = 0 if bad in ('identity', 'bootloader') else 1 if bad == 'readback' else 2
            self.assertEqual(amb.memory_write.call_count, expected)
            if expected == 2:
                self.assertEqual([x.args[0] for x in amb.memory_write.call_args_list], [0x0800B000, 0x08009000])
            amb.close.assert_called_once()

if __name__ == '__main__': unittest.main(verbosity=2)
