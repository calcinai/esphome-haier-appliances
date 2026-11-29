"""Offline UF2 slot/relocation/RAM audit; no hardware/network operations."""
import argparse
import hashlib
from io import BytesIO
import json
import os
from pathlib import Path
import struct

os.environ.setdefault("PLATFORMIO_CORE_DIR", str(Path(__file__).resolve().parents[1] / ".build/platformio"))

import ltchiptool
from uf2tool import OTAScheme, UploadContext
from uf2tool.models import UF2


def check_package(path):
    if not __debug__:
        raise RuntimeError("Package verification requires Python without -O/PYTHONOPTIMIZE")
    data = path.read_bytes()
    result = {"uf2_sha256": hashlib.sha256(data).hexdigest(), "uf2_bytes": len(data), "schemes": {}}
    for name, slot in (("DEVICE_DUAL_1", 1), ("DEVICE_DUAL_2", 2),
                       ("FLASHER_DUAL_1", 1), ("FLASHER_DUAL_2", 2)):
        uf2 = UF2(BytesIO(data)); uf2.read(block_tags=False)
        assert uf2.family.id == 0x22E0D6FC
        assert all(b.block_count == len(uf2.data) for b in uf2.data)
        ctx = UploadContext(uf2)
        assert ctx.board_name == "generic-rtl8710bn-2mb-788k"
        parts = ctx.collect_data(getattr(OTAScheme, name))
        offset = 0xB000 if slot == 1 else 0xD0000
        assert set(parts) == {offset}, (name, parts.keys())
        image = parts[offset].getvalue()
        assert 64 < len(image) <= 0xC5000
        assert image[:8] == b"81958711"
        ram_header = 32 + struct.unpack_from("<I", image, 8)[0]
        assert image[ram_header:ram_header + 8] == b"81958711"
        ram_length, ram_address = struct.unpack_from("<II", image, ram_header + 8)
        assert ram_address == 0x10005000
        ram_start = ram_header + 32
        assert ram_start + ram_length <= len(image), "Initialized RAM is truncated"
        assert image[ram_start + 8:ram_start + 15] == b"RTKWin\0"
        entry = struct.unpack_from("<I", image, ram_start)[0]
        assert entry & 1 and 0x08000000 + offset + 32 <= entry < 0x08000000 + offset + ram_header
        raw = (path.parent / f"image_ota{slot}.ram_2.r.bin").read_bytes()
        assert image[ram_start:ram_start + ram_length] == raw[:ram_length]
        packaged = (path.parent / f"image_ota{slot}.0x{offset:06X}.bin").read_bytes()
        assert image == packaged, "UF2 relocation differs from separately linked slot image"
        end = offset + len(image)
        result["schemes"][name] = {
            "slot": slot, "offset": offset, "end_exclusive": end,
            "erase_end_exclusive": (end + 0xFFF) & ~0xFFF,
            "image_bytes": len(image), "image_sha256": hashlib.sha256(image).hexdigest(),
            "entry_address": entry, "ram_destination": ram_address,
            "declared_ram_bytes": ram_length, "included_ram_bytes": len(image) - ram_start,
            "raw_ram_prefix_exact": True, "separately_linked_slot_image_exact": True,
        }
    result["ready_for_review"] = True
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("uf2", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = check_package(args.uf2)
    rendered = json.dumps(result, indent=2) + "\n"
    if args.output:
        args.output.write_text(rendered)
    print(rendered)
