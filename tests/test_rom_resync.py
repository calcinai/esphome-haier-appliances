"""Ordered ROM-control tests using no serial adapter, flash or network."""
from io import BytesIO
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import ltchiptool
from ltchiptool.soc.ambz.util import ambztool as module


class ROMResyncTests(unittest.TestCase):
    def fake(self, baud=115200):
        a = object.__new__(module.AmbZTool)
        a.s = SimpleNamespace(baudrate=baud)
        a.read_timeout = 1.0
        a.prev_timeout_list = []
        a.events = []
        a.set_baudrate = lambda n: (a.events.append(("host_baud", n)), setattr(a.s, "baudrate", n))
        a.write = lambda b: a.events.append(("wire", b))
        a.flush = lambda: a.events.append(("flush",))
        a.link = lambda: a.events.append(("link",))
        a.loud_handshake = lambda: a.events.append(("loud",))
        a.expect_ack = lambda label: a.events.append(("ack", label))
        a.xm = SimpleNamespace(send=Mock(return_value=True))
        return a

    def test_ordered_success_has_only_cancel_and_baud_control(self):
        a = self.fake()
        with patch.object(module, "sleep", side_effect=lambda n: a.events.append(("sleep", n))):
            a._rom_resync(115200)
        self.assertEqual(a.events, [
            ("host_baud", 115200), ("wire", b"\x18\x07\x18"), ("sleep", 0.2),
            ("host_baud", 1500000), ("link",), ("flush",), ("wire", b"\x05\x0d"),
            ("ack", "baud rate change"), ("host_baud", 115200), ("loud",)])
        a.xm.send.assert_not_called()

    def test_failed_ack_restarts_sequence_bounded_three(self):
        a = self.fake()
        a.expect_ack = Mock(side_effect=[TimeoutError("lost ACK"), RuntimeError("bad ACK"), None])
        with patch.object(module, "sleep"):
            a._rom_resync(115200)
        self.assertEqual(a.expect_ack.call_count, 3)
        self.assertEqual(a.events.count(("wire", b"\x18\x07\x18")), 3)
        self.assertEqual(a.events.count(("link",)), 3)
        self.assertEqual(a.s.baudrate, 115200)
        a.xm.send.assert_not_called()

    def test_exhaustion_raises_after_three_and_never_sends_payload(self):
        a = self.fake()
        a.link = Mock(side_effect=TimeoutError("not linked"))
        with patch.object(module, "sleep"), self.assertRaises(TimeoutError):
            a._rom_resync(115200)
        self.assertEqual(a.link.call_count, 3)
        a.xm.send.assert_not_called()

    def test_change_baud_maximum_three_total_attempts(self):
        a = self.fake(1500000)
        a.expect_ack = Mock(side_effect=TimeoutError("ACK missing"))
        with patch.object(module, "sleep"), self.assertRaises(TimeoutError):
            a.change_baudrate(115200)
        self.assertEqual(a.expect_ack.call_count, 3)
        self.assertEqual(a.events.count(("wire", b"\x18\x07\x18")), 2)
        a.xm.send.assert_not_called()

    def test_flash_eot_resync_does_not_repeat_xmodem(self):
        a = self.fake()
        a._change_baudrate_once = Mock(side_effect=[TimeoutError("lost"), TimeoutError("lost"), None])
        with patch.object(module, "sleep"):
            a.memory_write(0x08009000, BytesIO(b"\x00" * 4096))
        self.assertEqual(a.xm.send.call_count, 1)
        self.assertEqual(a._change_baudrate_once.call_count, 3)
        self.assertEqual(a.events.count(("wire", b"\x07")), 1)

    def test_flash_eot_exhaustion_still_does_not_repeat_xmodem(self):
        a = self.fake()
        a._change_baudrate_once = Mock(side_effect=TimeoutError("lost"))
        with patch.object(module, "sleep"), self.assertRaises(TimeoutError):
            a.memory_write(0x08009000, BytesIO(b"\x00" * 4096))
        self.assertEqual(a.xm.send.call_count, 1)
        self.assertEqual(a._change_baudrate_once.call_count, 3)

    def test_ram_helper_result_preserved_without_helper_reexecution(self):
        a = self.fake()
        a.change_baudrate = Mock()
        a.ram_boot = Mock()
        a.read = Mock(return_value=module.AMBZ_GREETING_TEXT + b"verified-result" + b"UARTIMG_Download")
        a._change_baudrate_once = Mock(side_effect=[TimeoutError("lost"), None])
        with patch.object(module, "sleep"):
            result = a.ram_boot_read(b"fake-readonly-helper")
        self.assertEqual(result, b"verified-result")
        self.assertEqual(a.ram_boot.call_count, 1)
        self.assertEqual(a._change_baudrate_once.call_count, 2)
        a.xm.send.assert_not_called()

    def test_bad_limits_and_unrelated_errors_are_not_retried(self):
        a = self.fake()
        for count in (0, 4):
            with self.assertRaises(ValueError): a._rom_resync(115200, attempts=count)
        with self.assertRaises(ValueError): a._rom_resync(12345)
        self.assertEqual(a.events, [])
        a._change_baudrate_once = Mock(side_effect=ValueError("bad caller input"))
        with self.assertRaises(ValueError): a.change_baudrate(115200)
        self.assertEqual(a._change_baudrate_once.call_count, 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
