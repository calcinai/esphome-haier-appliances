"""Backup-bound first installation on audited MK-QTWIFI-08(A) hardware.
Dry-run unless --execute is supplied. Never boots or programs eFuse.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
from io import BytesIO
import json
import logging
import os
from pathlib import Path
import struct
import time

ROOT = Path(__file__).resolve().parents[1]
os.environ.setdefault("PLATFORMIO_CORE_DIR", str(ROOT / ".build/platformio"))
BOOTLOADER_SHA256 = "2491da82ec702698acd189db0c90e8aefb90bf3ee050ff39db48381fbf353e13"
BOARD = "generic-rtl8710bn-2mb-788k"
FAMILY = 0x22E0D6FC
FLASH_SIZE = 0x200000
SECTOR = 0x1000
APP_START = 0xB000
APP_LIMIT = 0xD0000
SYSTEM_START = 0x9000


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def md5(data):
    return hashlib.md5(data).hexdigest()


@dataclass
class Plan:
    stock: bytes
    application: bytes
    system: bytes
    app_overlay: bytes
    final_overlay: bytes
    summary: dict


def create_plan(uf2_data: bytes, expected_sha: str, stock: bytes, raw_ram: bytes | None = None,
                *, stock_sha: str) -> Plan:
    # Imports are file-format parsers only; no serial port is opened here.
    import ltchiptool  # Initialize ltchiptool first: uf2tool otherwise has a circular import.
    from uf2tool import OTAScheme, UploadContext
    from uf2tool.models import UF2

    require(sha(stock[:SYSTEM_START]) == BOOTLOADER_SHA256, "Unaudited bootloader: do not use this installer")
    require(stock[0x195000:0x19D000] == b"\xff" * 0x8000, "Future KVS region is not blank")
    require(len(stock) == FLASH_SIZE and sha(stock) == stock_sha, "Original backup hash/size mismatch")
    require(len(expected_sha) == 64 and sha(uf2_data) == expected_sha.lower(), "UF2 SHA256 mismatch")
    uf2 = UF2(BytesIO(uf2_data))
    uf2.read(block_tags=False)
    ctx = UploadContext(uf2)
    require(uf2.family.id == FAMILY, "Wrong UF2 chip family")
    require(ctx.board_name == BOARD, "Wrong UF2 board")
    require(ctx.get_offset("ota1", 0) == APP_START, "Unexpected OTA1 layout")
    require(ctx.get_offset("ota2", 0) == APP_LIMIT, "Unexpected OTA2 layout")
    require(ctx.board.region("kvs")[:2] == (0x195000, 0x8000), "Unexpected KVS layout")
    chunks = []
    next_offset = APP_START
    while (item := ctx.read_next(OTAScheme.FLASHER_DUAL_1)) is not None:
        partition, relative, data = item
        offset = ctx.get_offset(partition, relative)
        require(partition == "ota1" and offset == next_offset, "UF2 has extra, overlapping or noncontiguous ranges")
        chunks.append(data)
        next_offset += len(data)
    payload = b"".join(chunks)
    require(64 < len(payload) <= APP_LIMIT - APP_START, "Application exceeds OTA1 bounds or is empty")
    require(payload[:8] == b"81958711", "Invalid XIP signature")
    xip_length = struct.unpack_from("<I", payload, 8)[0]
    ram_header = 32 + xip_length
    require(ram_header + 48 <= len(payload), "Missing RAM header/entry")
    require(payload[ram_header:ram_header + 8] == b"81958711", "Invalid RAM signature")
    ram_length, ram_address = struct.unpack_from("<II", payload, ram_header + 8)
    require(ram_address == 0x10005000 and 16 <= ram_length < 0x30000, "Unexpected RAM placement")
    ram_data = ram_header + 32
    require(payload[ram_data + 8:ram_data + 15] == b"RTKWin\0", "Stock bootloader validation signature mismatch")
    entry = struct.unpack_from("<I", payload, ram_data)[0]
    require(entry & 1 and 0x0800B020 <= (entry & ~1) < 0x08000000 + APP_START + ram_header, "Entry point outside OTA1 XIP")
    # Reject old packages with truncated initialized RAM; fix the packer first.
    declared_end = ram_data + ram_length
    require(len(payload) == declared_end, "Initialized RAM length differs from payload; rebuild with the RAM-tail patch")
    if raw_ram is not None:
        require(raw_ram[:ram_length] == payload[ram_data:], "Raw RAM artifact differs from packaged RAM")
    missing_zero_bytes = 0
    source_payload_sha = sha(payload)
    require(APP_START + len(payload) <= APP_LIMIT, "Effective payload exceeds OTA1")
    app_end = (APP_START + len(payload) + SECTOR - 1) & ~(SECTOR - 1)
    require(app_end <= APP_LIMIT, "Aligned application overlaps OTA2")
    application = payload + stock[APP_START + len(payload):app_end]
    require(len(application) % SECTOR == 0, "Application must comprise whole sectors")
    require(stock[SYSTEM_START:SYSTEM_START + 8] == struct.pack("<II", 0x08105000, 0xFFFFFFFE), "Stock boot selection differs from audited state")
    system = struct.pack("<II", 0x080D0000, 0xFFFFFFFF) + stock[SYSTEM_START + 8:SYSTEM_START + SECTOR]
    app_overlay = bytearray(stock)
    app_overlay[APP_START:app_end] = application
    final_overlay = app_overlay.copy()
    final_overlay[SYSTEM_START:SYSTEM_START + SECTOR] = system
    require(final_overlay[:SYSTEM_START] == stock[:SYSTEM_START], "Bootloader changed")
    require(final_overlay[0xA000:APP_START] == stock[0xA000:APP_START], "Calibration changed")
    require(final_overlay[app_end:] == stock[app_end:], "Bytes beyond application changed")
    summary = {
        "uf2_sha256": sha(uf2_data), "stock_sha256": stock_sha,
        "family": "realtek-ambz", "board": BOARD,
        "firmware": ctx.fw_name, "version": ctx.fw_version, "libretiny": ctx.lt_version,
        "source_application_payload_sha256": source_payload_sha,
        "effective_application_payload_sha256": sha(payload),
        "omitted_initialized_ram_zero_bytes_restored": missing_zero_bytes,
        "raw_ram_artifact_sha256": sha(raw_ram) if raw_ram is not None else None,
        "application_payload_bytes": len(payload),
        "application_write_start": APP_START, "application_write_end_exclusive": app_end,
        "application_write_bytes": len(application), "application_write_sha256": sha(application),
        "system_write_start": SYSTEM_START, "system_write_bytes": len(system),
        "system_write_sha256": sha(system),
        "system_changed_offsets": [SYSTEM_START + i for i, (a, b) in enumerate(zip(stock[SYSTEM_START:SYSTEM_START + SECTOR], system)) if a != b],
        "original_whole_flash_md5": md5(stock), "after_application_whole_flash_md5": md5(app_overlay),
        "final_whole_flash_md5": md5(final_overlay), "final_whole_flash_sha256": sha(final_overlay),
        "bootloader_calibration_current_stock_ota2_preserved": True,
        "application_boot_requested": False,
    }
    return Plan(stock, application, system, bytes(app_overlay), bytes(final_overlay), summary)


class Audit:
    def __init__(self, path):
        self.file = os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w")

    def record(self, event, **fields):
        record = {"time_utc": datetime.now(timezone.utc).isoformat(), "event": event, **fields}
        self.file.write(json.dumps(record, sort_keys=True) + "\n")
        self.file.flush()
        os.fsync(self.file.fileno())
        print(json.dumps(record, sort_keys=True), flush=True)


def execute(plan: Plan, port: str, audit: Audit, physical_efuse: bytes | None = None):
    from ltchiptool.soc.ambz.util.ambztool import AmbZTool
    from ltchiptool.soc.ambz.util.ambzcode import AmbZCode
    from ltchiptool.util.logging import LoggingHandler

    LoggingHandler.get().level = logging.INFO
    stage = "opening_port"
    amb = None
    try:
        audit.record(stage, port=port)
        amb = AmbZTool(port, baudrate=115200, read_timeout=1.0, link_timeout=10.0, retry_count=3)
        amb.disconnect()
        time.sleep(0.2)
        amb.set_baudrate(1500000)
        amb.link()
        amb.change_baudrate(115200)
        stage = "read_only_preflight"
        audit.record(stage)
        require(physical_efuse is not None and len(physical_efuse) == 256, "Physical identity backup required")
        live_efuse = amb.ram_boot_read(AmbZCode.read_efuse_raw(offset=0)
                                     + AmbZCode.print_data(length=256))
        require(live_efuse == physical_efuse, "Connected module is not the backed-up module")
        audit.record("physical_identity_verified", sha256=sha(live_efuse))
        ident = amb.ram_boot_read(
            AmbZCode.read_chip_id(offset=0) + AmbZCode.read_flash_id(offset=1)
            + AmbZCode.read_data_md5(address=0x08000000, length=FLASH_SIZE, offset=4)
            + AmbZCode.print_data(length=20))
        require(len(ident) == 20 and ident[:4] == bytes.fromhex("ffc84015"), "Physical device identity mismatch")
        require(ident[4:].hex() == md5(plan.stock), "Live flash differs from verified original; aborting before writes")
        programmed_identity = amb.ram_boot_read(AmbZCode.read_efuse_logical_map()
                                               + AmbZCode.print_data(length=1, address=0x1000311A))
        require(len(programmed_identity) == 1 and programmed_identity != b"\xff",
                "SDK would initialize blank eFuse identity; aborting before writes")
        audit.record("preflight_passed", original_flash_md5=ident[4:].hex())

        def whole_digest(expected, event):
            digest = amb.ram_boot_read(AmbZCode.read_data_md5(address=0x08000000, length=FLASH_SIZE)
                                       + AmbZCode.print_data(length=16))
            require(len(digest) == 16 and digest.hex() == md5(expected), "Whole-flash digest mismatch: " + event)
            audit.record(event, md5=digest.hex())

        def write_verify(offset, data, label):
            nonlocal stage
            require(offset in (APP_START, SYSTEM_START) and len(data) % SECTOR == 0, "Unapproved write range")
            stage = label + "_write_started"
            audit.record(stage, offset=offset, length=len(data), sha256=sha(data), partial_write_possible=True)
            amb.memory_write(0x08000000 | offset, BytesIO(data))
            stage = label + "_readback_started"
            audit.record(stage)
            actual = b"".join(amb.flash_read(offset=offset, length=len(data), hash_check=True))
            require(actual == data, label + " readback differs from planned bytes")
            stage = label + "_verified"
            audit.record(stage, bytes_verified=len(actual), sha256=sha(actual))

        write_verify(APP_START, plan.application, "application")
        # Before changing boot selection, prove every other flash byte is intact.
        whole_digest(plan.app_overlay, "whole_flash_after_application_verified")
        write_verify(SYSTEM_START, plan.system, "system")
        whole_digest(plan.final_overlay, "final_whole_flash_verified")
        stage = "verified_install_complete_left_in_rom"
        audit.record(stage, application_booted=False)
    except BaseException as error:
        audit.record("aborted", stage=stage, error_type=type(error).__name__, error=str(error),
                     automatic_restore_attempted=False, application_boot_requested=False)
        raise
    finally:
        if amb is not None:
            amb.close()
        audit.record("port_closed", last_stage=stage)


def load_backup(folder):
    manifest = json.loads((folder / "backup-manifest.json").read_text())
    require(manifest.get("byte_for_byte_match") is True, "Backup did not complete twice")
    require({x["file"] for x in manifest.get("backups", [])} == {"factory-flash-read1.bin", "factory-flash-read2.bin"}, "Missing flash manifest entries")
    require({x["file"] for x in manifest.get("efuse_backups", [])} == {"efuse-physical.bin", "efuse-logical.bin"}, "Missing identity manifest entries")
    require(all(x.get("chip_hash_verified") is True for x in manifest["backups"]), "Flash reads were not chip-hash verified")
    for field in ("backups", "efuse_backups"):
        for item in manifest[field]:
            require(Path(item["file"]).name == item["file"], "Invalid backup filename")
            data = (folder / item["file"]).read_bytes()
            require(len(data) == item["bytes"] and sha(data) == item["sha256"], "Backup digest/size mismatch")
    stock = (folder / "factory-flash-read1.bin").read_bytes()
    require(stock == (folder / "factory-flash-read2.bin").read_bytes(), "Backup copies differ")
    require(len(stock) == FLASH_SIZE, "Backup must be exactly 2 MiB")
    physical = (folder / "efuse-physical.bin").read_bytes()
    logical = (folder / "efuse-logical.bin").read_bytes()
    from ltchiptool.soc.amb.efuse import efuse_physical_to_logical
    require(len(physical) == 256 and len(logical) == 512
            and efuse_physical_to_logical(physical) == logical, "Invalid eFuse backup pair")
    require(logical[0x11A] != 0xFF, "SDK would initialize blank eFuse identity")
    return stock, physical


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("uf2", type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--backup", type=Path, required=True)
    parser.add_argument("--execute", action="store_true")
    parser.add_argument("--port")
    parser.add_argument("--log", type=Path)
    args = parser.parse_args()
    stock, physical = load_backup(args.backup)
    plan = create_plan(args.uf2.read_bytes(), args.sha256, stock, stock_sha=sha(stock))
    print(json.dumps({"dry_run": not args.execute, **plan.summary}, indent=2), flush=True)
    if not args.execute:
        return
    require(args.log is not None and args.port, "--execute requires --port and a new durable --log path")
    from patch_ltchiptool import verify_patches
    verify_patches()
    audit = Audit(args.log)
    try:
        audit.record("approved_plan", **plan.summary)
        execute(plan, args.port, audit, physical)
    finally:
        audit.file.close()


if __name__ == "__main__":
    main()
