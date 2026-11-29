import unittest
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from haier_uart import FrameStream, crc16_arc, decode, encode, make_key, XOR_TABLE


class ReferenceCodecTests(unittest.TestCase):
    def test_crc_standard_check_value(self):
        self.assertEqual(crc16_arc(b"123456789"), 0xBB3D)

    def test_empty_version_request(self):
        wire = bytes.fromhex("ff ff 08 00 00 00 00 00 00 61 69")
        self.assertEqual(encode(0x61), wire)
        self.assertEqual(decode(wire)["command"], 0x61)

    def test_original_firmware_version_request(self):
        wire = bytes.fromhex("ff ff 0a 00 00 00 00 00 00 61 00 07 72")
        self.assertEqual(encode(0x61, b"\0\x07"), wire)
        self.assertEqual(decode(wire)["payload"], b"\0\x07")

    def test_original_firmware_crc_key_announcement(self):
        wire = bytes.fromhex("ff ff 0b 40 00 00 00 00 00 64 01 00 03 b3 01 29")
        self.assertEqual(encode(0x64, bytes.fromhex("01 00 03"), crc=True), wire)
        self.assertEqual(decode(wire)["command"], 0x64)
        corrupt = wire[:-1] + bytes([wire[-1] ^ 1])
        with self.assertRaisesRegex(ValueError, "CRC16"):
            decode(corrupt)

    def test_public_washer_frame_crc_escape(self):
        # Raw capture, not its prose interpretation: github.com/Ogawa-Kazuma/haier-decoder-1,
        # commit 2656300c9dced1d4c0fecde1e0ef2ffe518ffc8b, startupMachine.txt.
        wire = bytes.fromhex("ff ff 28 40 00 00 00 00 00 71 20 1c 51 89 0c 31 c3 08 05 03 00 21 80 00 78 45 00 00 00 03 00 00 00 00 00 00 00 00 00 00 00 40 a0 ff 55 87")
        frame = decode(wire)
        self.assertEqual(frame["command"], 0x71)
        self.assertEqual(frame["payload"][:3], bytes.fromhex("20 1c 51"))

    def test_escaped_data_changes_plain_checksum(self):
        wire = bytes.fromhex("ff ff 09 00 00 00 00 00 00 02 ff 55 5f")
        self.assertEqual(encode(2, b"\xff"), wire)
        self.assertEqual(decode(wire)["payload"], b"\xff")

    def test_escaped_checksum_not_in_its_own_sum(self):
        wire = bytes.fromhex("ff ff 08 00 00 00 00 00 00 f7 ff 55")
        self.assertEqual(encode(0xF7), wire)
        self.assertEqual(decode(wire)["checksum"], 255)

    def test_xor_starts_at_command_and_sums_plaintext(self):
        key = bytes.fromhex("b4 1c 84")
        wire = bytes.fromhex("ff ff 0a 80 00 00 00 00 00 b6 e3 83 92")
        self.assertEqual(make_key(0, 3), key)
        self.assertEqual(encode(2, bytes.fromhex("ff 07"), key=key), wire)
        self.assertEqual(decode(wire, key=key)["payload"], bytes.fromhex("ff 07"))

    def test_key_wraps_256_byte_table(self):
        self.assertEqual(len(XOR_TABLE), 256)
        self.assertEqual(make_key(255, 3), bytes.fromhex("8d b4 1c"))

    def test_bad_inputs_rejected(self):
        bad = ["ff ff 08 00", "ff ff 08 00 00 00 00 00 00 61 68",
               "ff ff 08 00 00 00 00 00 00 f7 ff", "00 00 08 00 00 00 00 00 00 61 69"]
        for item in bad:
            with self.subTest(item=item), self.assertRaises(ValueError):
                decode(bytes.fromhex(item))

    def test_stream_chunking_and_resync(self):
        frames = [bytes.fromhex("ff ff 08 00 00 00 00 00 00 f7 ff 55"),
                  bytes.fromhex("ff ff 09 00 00 00 00 00 00 02 ff 55 5f")]
        capture = b"noise\xff" + frames[0] + b"\xff\xff\x01bad" + frames[1]
        for chunk_size in range(1, len(capture) + 1):
            stream = FrameStream()
            result = []
            for start in range(0, len(capture), chunk_size):
                result.extend(stream.feed(capture[start:start + chunk_size]))
            self.assertEqual(result, frames)

    def test_firmware_size_limits(self):
        with self.assertRaises(ValueError):
            encode(1, b"\0" * 247)
        with self.assertRaises(ValueError):
            encode(1, b"\xff" * 125)

    def test_stream_reports_noise_and_partial_capture(self):
        stream = FrameStream()
        self.assertEqual(stream.feed(b"noise\xff\xff\x08"), [])
        self.assertEqual(stream.skipped_bytes, 5)
        self.assertEqual(stream.buffer, b"\xff\xff\x08")

    def test_cli_binary_hex_and_key_tracking(self):
        capture = bytes.fromhex("ff ff 0b 40 00 00 00 00 00 64 01 00 03 b3 01 29 ff ff 0a 80 00 00 00 00 00 b6 e3 83 92")
        with tempfile.TemporaryDirectory() as directory:
            for option, contents in (("--binary", capture), ("--hex-file", capture.hex().encode())):
                path = Path(directory) / "capture"
                path.write_bytes(contents)
                run = subprocess.run([sys.executable, str(Path(__file__).with_name("haier_uart.py")), option, str(path), "--track-keys", "--direction", "module_to_washer"], capture_output=True, text=True)
                self.assertEqual(run.returncode, 0, run.stderr)
                records = [json.loads(line) for line in run.stdout.splitlines()]
                self.assertEqual(records[0]["key_update"], {"seed": 0, "length": 3})
                self.assertEqual(records[1]["payload"], "ff07")
                self.assertEqual(records[1]["direction"], "module_to_washer")
                self.assertEqual(records[-1]["capture_summary"]["errors"], 0)

    def test_cli_reports_corrupt_and_incomplete_capture(self):
        run = subprocess.run([sys.executable, str(Path(__file__).with_name("haier_uart.py")), "ff ff 08 00 00 00 00 00 00 61 68 ff ff 08"], capture_output=True, text=True)
        self.assertEqual(run.returncode, 1)
        records = [json.loads(line) for line in run.stdout.splitlines()]
        self.assertEqual(records[0]["error"], "Additive checksum mismatch")
        self.assertEqual(records[-1]["capture_summary"]["incomplete_bytes"], "ffff08")


if __name__ == "__main__":
    unittest.main()
