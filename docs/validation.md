# Validation record and remaining work

## v3.14 hardware check, 3 December 2026

The WH1260F1 washing machine and DH8060C1 dryer both booted the [packaged v3.14 UF2](../firmware/v3.14/) over encrypted OTA. Its SHA256 is `61ad7775c1d19bbcc2bc93c722a582721f3a77d9b2f1bff1e7f8152e7fe79a8e`. Both modules reported the correct appliance identity and a working UART after reboot.

Home Assistant discovered Start⁄Pause, Cycle Status, Run State and the three-step display brightness slider on both appliances. On the washing machine, the API also advertised both dosing sliders, the soil slider, and the panel temperature and spin speed choices. The dryer still reported Running after the Wi-Fi module rebooted. These checks verified discovery and live readback. The hardware checks did not exercise every command or a first serial installation of this version.

## v3.11 hardware check, 3 December 2026

The DH8060C1 dryer and WH1260F1 washing machine both accepted the same encrypted OTA image and reconnected to Home Assistant with their existing pairing keys. The update ran after the end of each appliance's previous cycle. Its UF2 SHA256 was `83202613f7730456af9805cd034957ab8b9ff6548eaf9708876af0259c570508`.

Both modules identified their appliance and exchanged valid UART frames. Home Assistant received Remote Mode and one Time Remaining value for each appliance. The dryer reported a running countdown and the washing machine reported its idle programme duration. Live checks used state subscriptions only. Start permission, rejection handling and Wi-Fi commissioning recovery were exercised in the host tests.

## Hardware release v3.9 — 29 November 2026

Exact installed UF2 SHA256:

```text
e168cf435179dcc6334f2b6fa1bb2e7de4dba644e4dd59cb05036ed2fced637c
```

Both modules received this image through authenticated encrypted native OTA after an idle-state preflight. They reconnected using the existing API key. The image was built at `2026-11-29 20:20:11 +1300`, ESPHome 2026.11.1, LibreTiny 1.14.0, project version 3.9.

| Final observation | DH8060C1 dryer | WH1260F1 washing machine |
|---|---:|---:|
| Capture duration | 75 s | 75 s |
| Discovered entities, including disabled diagnostics | 77 | 86 |
| Control representations | 16 | 27 |
| Programme choices | 18 | 15 |
| Valid-frame counter | 10 → 70 | 3 → 19 |
| Invalid frames | 0 | 0 |
| API disconnects | 0 | 0 |
| Programme | Everyday | Everyday |
| Running / Run State | false / Paused or idle | false / Paused or idle |
| Power hidden by default | Yes | Yes |
| Standard short names/entity hashes | Verified | Verified |

The v3.9 inventory retained v3.8 metadata/options while removing appliance-name prefixes. There were 91 renamed entities across both inventories. The user planned a later HA re-add; a fresh HA registration and HomeKit migration were not part of that final firmware capture.

No appliance-setting commands were sent in this final verification. This was a short health capture, not a full-cycle test, power-failure campaign or long-term stability guarantee.

## How the implementation developed

1. Identified the CP2102 port, captured the separate diagnostic UART and entered the ROM via `LOG_U_OUT` strapping. The working link used a 1.5 Mbaud handshake and 115200 transfer.
2. Read the first module's 2 MiB flash twice with matching hashes, then independently backed up the second module and eFuse identity. Read-only RAM helpers avoided flash/eFuse programming.
3. Recovered E++ framing/CRC/XOR and the stock generic forwarding behaviour. Compared the reference codec against original ARM functions and independent public captures.
4. Located exact Haier dictionaries and matched the modules to live appliance TypeIDs. Similar stock application code did not imply interchangeable device backups.
5. Preserved the stock bootloader/calibration, installed the application in the audited dual-slot layout, and verified readback before changing the boot selector.
6. Fixed the Realtek receive-enable/idle-interrupt issue, RX buffer/count race, and initialized-RAM truncation in packaging. These explain why a clean compile alone was insufficient.
7. Implemented phone commissioning with retained Wi-Fi-reset pairing and new-key full factory reset; fixed POST parsing and scan/session races observed on the bench.
8. Added model-gated controls and compatible periodic feedback. User panel videos correlated with HA history established all 33 offered programme labels and the dryer delay-unit correction.
9. Curated entity visibility, added native Running start/pause representation, hid unverified Power, and adopted standard short ESPHome names in v3.9.

## Offline evidence

The checked-in test runner exercises actual component/portal C++ with ASan/UBSan, Python schemas and dictionary maps, browser-page logic with Node WebCrypto, and fault-injected serial install/restore logic. Public panel fixtures contain derived labels/wire codes and delay values, not personal history or video files.

Historical research additionally passed 184 original-ARM codec comparisons, 231 frames from an independent public capture, 1,416 C++ differential codec cases and a million-byte malformed-stream exercise. These describe completed research checks, not the number of tests in the current `tools/test.sh` command. The optional ARM oracle is retained for those who possess the matching private image.

The release [package audit](../firmware/v3.9/package-audit.json) verifies all four UF2 schemes, separate OTA1/OTA2 linked-image equality, Thumb entry points and all 4,672 initialized RAM bytes. Application payload per slot is 523,456 bytes; the UF2 is 1,047,552 bytes. Static RAM reported by the original build was 42,764 bytes.

## Limits that remain

- Physical effects and accepted operating conditions of every remote setting, including Power and delay setters.
- Reliable distinction between initial idle, paused and finished, plus door-state polarity where undocumented.
- Full-cycle/long-duration behaviour, weak-signal operation and interrupted power/write recovery on hardware.
- A complete physical factory restoration with the new generic restoration wrapper; its failure ordering is tested offline.
- Other modules, bootloader revisions, appliances and non-laundry model dictionaries.
- An in-place factory-to-ESPHome conversion through stock cloud OTA; no verified route was found.

The public repository's build/test results are separate from the above installed-image evidence. Changes to packaging paths and build setup are validated offline; neither appliance is flashed as part of publishing this repository.

## Public repository build check

The portable repository was built successfully in a fresh project-local Python/PlatformIO environment. Its new UF2 passed all four scheme/slot/RAM comparisons; the offline suite and ESPHome configuration validation passed. Fresh ESPHome package sources matched the earlier build environment byte for byte. [Machine-readable result](../research/repository-validation.json).

The fresh output has a different hash and is 96 bytes larger per slot because compilation metadata/source paths differ. It was not flashed. The distributed v3.9 image retains the original hardware-tested hash. Its Realtek assertion strings contain the original compiler source paths; they contain no Wi-Fi credentials, API keys or device network settings.
