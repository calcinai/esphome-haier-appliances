# Backup, first flash and recovery

This procedure is for the audited **MK-QTWIFI-08(A) RTL8710BN / 2 MiB** module. The scripts refuse an unknown bootloader/layout, wrong physical module or changed backup. They do not make a different board revision compatible. Use a terminal on macOS or Linux; these shell commands have not been tested on Windows.

## 1. Prepare tools and identify the port

From the repository root, create a local environment. Python 3.12–3.15 is suitable for the combined toolchain; standalone serial tools were originally tested on Python 3.11.

```sh
python3 -m venv .venv-flash
.venv-flash/bin/python -m pip install -r requirements-flash.txt
.venv-flash/bin/python tools/patch_ltchiptool.py
.venv-flash/bin/python -m serial.tools.list_ports -v
```

On macOS, `system_profiler SPUSBDataType` lists USB devices. Match the Silicon Labs adapter, then use its `/dev/cu.*` port. On Linux the port is commonly `/dev/ttyUSB*`; identify it rather than copying an example blindly. Close other serial programs.

The four included ltchiptool fixes bound reads during continuous ROM NAKs, allow ROM UART settling, recover only the control link, and preserve initialized zero bytes in packaged RAM. Their final source hashes are checked. If patching fails halfway, recreate the disposable virtual environment; do not continue with a partially patched tool.

Optional **receive-only** normal boot log on macOS/Linux:

```sh
mkdir -p private
.venv-flash/bin/python tools/capture_uart.py --help
.venv-flash/bin/python tools/capture_uart.py --port /dev/cu.YOUR_ADAPTER --seconds 45 --stem private/normal-boot
```

Read the [wiring guide](hardware.md). For log capture, connect only adapter RX and GND, power normally, and start the capture before power-cycling. Treat logs as private: stock firmware may print network or cloud identifiers.

## 2. Make and preserve your own factory backup

Disconnect the original appliance connector and wire bench power/serial as shown. Enter ROM mode using the temporary `LOG_U_OUT` pull-down. Then:

```sh
.venv-flash/bin/python tools/backup.py \
  --port /dev/cu.YOUR_ADAPTER --output private/my-module-factory
```

This creates two complete 2 MiB flash reads, physical and logical eFuse reads, and a manifest. It checks chip-side hashes, eFuse conversion and byte-for-byte equality. Temporary helpers execute in RAM; no flash or eFuse programming occurs. The output directory must be new. A failed or incomplete read is not an acceptable backup.

Keep a second private copy of the entire folder on another disk. Flash contains device-specific identity, provisioning data and possibly credentials. Never upload it to a public issue. **Each module needs its own backup**, even when its application matches another module's.

## 3. Inspect the first-install plan

Use the packaged release, or a source build that passed the four-scheme package audit. For the committed v3.14 release:

```sh
.venv-flash/bin/python tools/check_ota_package.py firmware/v3.14/fpa-appliance-v3.14.uf2
.venv-flash/bin/python tools/install.py firmware/v3.14/fpa-appliance-v3.14.uf2 \
  --sha256 61ad7775c1d19bbcc2bc93c722a582721f3a77d9b2f1bff1e7f8152e7fe79a8e \
  --backup private/my-module-factory
```

This is an offline dry run: no serial port opens. It checks the exact image hash, chip family, board, contiguous OTA1 data, boot signatures, entry point, complete initialized RAM, protected regions and the audited stock boot selection. Review the printed ranges/hashes.

## 4. Install application first, boot selector last

With the module still in ROM mode and stable bench power:

```sh
.venv-flash/bin/python tools/install.py firmware/v3.14/fpa-appliance-v3.14.uf2 \
  --sha256 61ad7775c1d19bbcc2bc93c722a582721f3a77d9b2f1bff1e7f8152e7fe79a8e \
  --backup private/my-module-factory \
  --port /dev/cu.YOUR_ADAPTER --log private/install-01.jsonl --execute
```

The live preflight compares physical eFuse identity, chip/flash IDs and whole-flash digest to your backup. It also rejects a blank SDK identity field that would cause the SDK to initialize eFuse on boot. It writes OTA1, verifies exact readback and the whole-flash overlay, then updates/verifies the system sector. The log is created exclusively and flushed to disk at each stage. It does not automatically boot, restore or repeat a failed data transfer.

After `verified_install_complete_left_in_rom`, power off and remove the USB/bench wiring. Refit the module while the appliance is unplugged. Power the appliance normally, enable Wi-Fi on its panel, and follow [phone setup](commissioning.md). A boot on the bench cannot identify the appliance; a normal reboot after reconnection allows profile selection before HA discovery.

## Layout and preservation

Addresses below are flash offsets, with end addresses exclusive. The CPU maps flash at `0x08000000`.

| Region | Start | End | First installation |
|---|---:|---:|---|
| Stock bootloader/reserved | `0x000000` | `0x009000` | Preserved |
| System/OTA selection | `0x009000` | `0x00A000` | First 8 bytes changed; remainder preserved |
| Calibration | `0x00A000` | `0x00B000` | Preserved |
| ESPHome OTA1 | `0x00B000` | `0x0D0000` | Application written; trailing bytes preserved |
| ESPHome OTA2 | `0x0D0000` | `0x195000` | Not written by first install |
| ESPHome preferences/KVS | `0x195000` | `0x19D000` | Must be blank in factory backup |
| User data | `0x19D000` | `0x1FF000` | Preserved by first install |
| RDP | `0x1FF000` | `0x200000` | Preserved |

Both tested stock modules had bootloader/reserved SHA256 `2491da82ec702698acd189db0c90e8aefb90bf3ee050ff39db48381fbf353e13`. Stock system words were `0x08105000, 0xFFFFFFFE`; the new layout uses `0x080D0000, 0xFFFFFFFF` to select OTA1. The original stock OTA2 app at `0x105000` survives the initial application write, **but later OTA updates overwrite it**. It is not a substitute for an external backup.

## Failure and factory restoration

If a transfer or readback fails, stop. Leave the module in ROM, retain the audit log and restore from the module's own verified backup after fixing the link/power problem. Do not force the installer past an unknown live-flash digest. Its strict preflight intentionally rejects partial installs and already-converted devices.

The restoration tool verifies the backup and physical module, requires the live bootloader/calibration to match, restores applications/preferences, verifies readback, and restores the stock selector last. It never writes eFuse or replaces the bootloader. Restore erases the new ESPHome Wi-Fi/pairing preferences and returns the original backed-up state, including any old factory provisioning data.

```sh
.venv-flash/bin/python tools/restore.py --backup private/my-module-factory
# After reviewing that dry run, with the same module in ROM mode:
.venv-flash/bin/python tools/restore.py --backup private/my-module-factory \
  --port /dev/cu.YOUR_ADAPTER --log private/restore-01.jsonl --execute
```

Power-cycle normally only after full verification. A changed bootloader/calibration, missing identity backup or unreadable flash needs manual investigation; this tool deliberately refuses those cases. The generic restoration wrapper has offline fault-injection coverage but has not been exercised as a full factory restoration on an appliance.

For later ESPHome updates use [encrypted OTA](development.md#ota-updates), not the first-install script. There was no verified path from factory firmware to this image without opening/removing the module: stock cloud OTA is not ESPHome OTA, and a Wi-Fi reset does not expose the ROM loader over the network.

The owner's earlier factory-firmware work did achieve commissioning and redirection to a different cloud/MQTT host. Certificate pinning remained unresolved and appliance commands did not work through that route. That result establishes commissioning, not a method of installing this image; see [the earlier-work notes](protocol.md#earlier-work-with-the-factory-firmware).
