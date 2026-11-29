# Building, testing and updating

The source targets **ESPHome 2026.11.1**, **LibreTiny 1.14.0**, `generic-rtl8710bn-2mb-788k`, and the Realtek Ameba1 framework selected by that platform (`v2022.06.21`). Python build tools use pinned ESPHome/PlatformIO/ltchiptool versions. Do not upgrade the vendored Wi-Fi/portal components independently of ESPHome without reviewing their API and preferences behaviour.

## Build

Install Python 3.12–3.15, a shell, `git` and `patch`. First build needs Internet access to fetch official toolchain/framework dependencies. From the root:

```sh
PYTHON=python3 tools/build.sh
```

This creates `.venv-build/` and `.build/`, installs the pinned packages, and patches **both** the build environment and LibreTiny's separate packer environment. All cache/toolchain changes stay inside the repository. It compiles the YAML, then validates the UF2's device/flasher variants against the separately linked OTA1/OTA2 images and raw initialized RAM.

Outputs are in `.build/appliance/.pioenvs/fpa-appliance/`; the audit is `.build/package-audit.json`. Keep these five artifacts together:

```text
firmware.uf2
image_ota1.0x00B000.bin
image_ota2.0x0D0000.bin
image_ota1.ram_2.r.bin
image_ota2.ram_2.r.bin
```

Only the UF2 is given to the installer/OTA sender. The `.bin` files are independent verification artifacts, not instructions to flash four files manually. Hash your new UF2; do not reuse the published v3.9 hash for a rebuild. Build timestamps/paths can change the output even with equivalent source.

The committed [v3.9 package](../firmware/v3.9/) is the exact image tested on both appliances. Repository configuration changes only make the build path portable and explicitly pin the same framework version. A fresh compilation is checked offline; it is not automatically a new hardware-tested release.

## Important fixes carried by this tree

- LibreTiny UART RX enable and receive/idle interrupts restored after initialization; 1024-byte serial ring.
- Interrupt-safe one-byte receive-count handling to avoid lost buffered-byte counts.
- Exact TypeID gating, profile-specific exposure before discovery and standard ESPHome entity names.
- Both `6D01` and dictionary-compatible `7D01` feedback; serialized writes with no optimistic success or automatic write retry.
- POST body parsing, bounded sessions, session-race checks and deferred Realtek scan/AP transitions.
- Runtime key persistence shared by encrypted native API/OTA, including safe mode; factory-reset erasure verification.
- ltchiptool continuous-NAK timeout, ROM settling/resynchronization, and initialized-RAM zero-tail preservation.

The RAM-tail patch matters for OTA as well as serial installation. An older packer stripped trailing zero bytes while keeping a header that declared them present. The first installer now rejects truncated packages instead of repairing them heuristically. ESPHome's pinned platform tooling also patches the AmebaZ linker so ISR code appears in extracted RAM for both slots.

## Offline checks

After creating the build environment, install Node.js and a C++ compiler with ASan/UBSan (Apple Clang was used; CI uses Clang). Run:

```sh
tools/test.sh
```

Tests compile the actual protocol/runtime/portal code against small platform fakes, check both vendor maps and panel correlations, exercise profile names and provisioning transitions, and fault-inject the installer. No serial port, appliance control, cloud account or HA instance is needed.

The optional original-ARM oracle requires a private reference backup and Unicorn 2.1.4:

```sh
.venv-flash/bin/python -m pip install unicorn==2.1.4
.venv-flash/bin/python protocol/validate_against_firmware.py /path/to/private/reference-dryer-backup.bin
```

It only runs memory-mapped routines; some sandbox environments disallow Unicorn JIT memory. The ordinary offline suite does not need that dump.

## YAML changes and provenance

Edit `esphome/packages/known-models.yaml` to add/change model profiles, and update `control-map.json`/panel evidence when changing an exposed command. Their regression test checks the index against actual YAML and vendor data. There is no dependency on the private scripts that first generated the profiles.

`esphome/components/haier_appliance/` is the reusable external component. The vendored `wifi` and `captive_portal` replacements are specifically tied to the RTL87xx phone-commissioning image. The passive ESP32 configuration uses upstream Wi-Fi/API and its own `secrets.yaml`; it does not inherit this portal. Never commit that file.

After editing `phone-setup.html`, regenerate `captive_index.h` with `tools/generate_portal.py` and run the portal tests. The checked-in header is a deterministic gzip of the page. Preserve upstream licences and review markers when rebasing vendored code.

## OTA updates

Use encrypted native ESPHome OTA on TCP **8892**, authenticated with the same saved key as API. The wrapper checks the UF2 hash, package structure, target MAC, project name, UART connection and `Paused / idle` state before upload. Enter the key privately at its terminal prompt; it is never passed on the command line or written to a file.

```sh
.venv-build/bin/python tools/ota.py firmware/v3.9/fpa-appliance-v3.9.uf2 \
  --sha256 e168cf435179dcc6334f2b6fa1bb2e7de4dba644e4dd59cb05036ed2fced637c \
  --host YOUR_DEVICE_ADDRESS --mac AA:BB:CC:DD:EE:FF
# Repeat with --upload after preflight and while the appliance is idle.
```

The wrapper refuses unavailable/unknown running state; do not update during a cycle. Credentials and pairing survive OTA because the application slots are separate from KVS. No HTTP or plaintext fallback is used. Upload acceptance is not proof of a successful reboot: wait for API reconnection, verify project version, model and advancing valid-frame count. Retain the physical ROM recovery route and original backup.

## Contributions

A useful compatibility report includes module label/chip/flash geometry, exact live TypeID, dictionary source/hash, model, firmware version, and a short redacted capture tied to a labelled panel action. Do not post full flash/eFuse dumps, keys, Wi-Fi credentials, recovery files or unrelated HA logs. State whether a command was merely encoded, acknowledged, reflected in status or physically observed.
