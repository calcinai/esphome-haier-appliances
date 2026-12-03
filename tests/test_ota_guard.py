import subprocess
import sys
import unittest
from pathlib import Path


class CycleGuardTest(unittest.TestCase):
    def test_upload_requires_independent_cycle_confirmation(self):
        tool = Path(__file__).resolve().parents[1] / "tools/ota.py"
        result = subprocess.run(
            [sys.executable, str(tool), "unused.uf2", "--host", "unused", "--mac", "unused",
             "--sha256", "unused", "--upload"],
            capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, 2)
        self.assertIn("Uploads require --cycle-finished", result.stderr)
