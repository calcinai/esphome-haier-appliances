# Haier E++ protocol and reverse engineering

This implementation combines the original module's transport code, Haier's exact TypeID dictionaries, independent public protocol work and observed panel changes. Firmware alone establishes framing and forwarding, but not all user-facing field meanings.

The two stock module applications were identical. They cache and forward largely opaque appliance attributes to the vendor stack, while the server/SDK dictionary supplies semantic mappings. It is therefore possible to recover a generic local transport from firmware, but programme labels, optional capabilities and physical command effects need model-specific evidence.

## Earlier work with the factory firmware

Before this replacement firmware, the owner had already reverse-engineered enough of the factory firmware to commission both appliances and point them at a different cloud/MQTT host. Certificate pinning remained a blocker, and that route did not produce working appliance commands. These are observations from the owner's earlier work; the procedure has not been reproduced or packaged in this repository. Factory commissioning and endpoint redirection should therefore not be described as impossible, or confused with working control or a verified way to install ESPHome over stock OTA.

## Transport

Appliance UART0 uses **PA23 TX / PA18 RX, 9600 8N1**. Diagnostic LOG UART2 is separate. The portable reference is [haier_uart.py](../protocol/haier_uart.py); production firmware uses [haier_codec.h](../esphome/components/haier_appliance/haier_codec.h).

```text
FF FF | L | flags | header[5] | command | payload[N] | checksum | [CRC16]
L = 8 + N
```

`L` counts itself through the last payload byte. Logical length is `L+3`, or `L+5` with CRC. After the initial sync, each `FF` becomes `FF 55`, including checksum/CRC bytes. There is no delimiter at the end.

- Flag `0x40` enables CRC; `0x80` enables repeating-key XOR. Other bits/header bytes are retained and used for transaction correlation.
- Plaintext checksum is the sum of the **stuffed** length-through-payload bytes modulo 256. Inserted `55` bytes count; escaping the checksum itself does not.
- XOR transforms command and payload only. Its checksum instead sums **unescaped plaintext** length-through-payload. Do not use the plaintext escaped-byte rule for XOR frames.
- CRC is CRC16/ARC, reflected polynomial `0xA001`, initial value zero, no final XOR. It covers unescaped length-through-plaintext-payload with flags set, excludes checksum, and is appended **high byte first**, then escaped.
- XOR is appliance-bus obfuscation, not network security. It is unrelated to the per-device ESPHome API/OTA encryption key.

Command `64` announces `01 <seed> <key length>` or `00` to disable. The key is a window of the firmware's fixed 256-byte table; indexing wraps at 256 and XOR restarts at index zero for each packet. Capturing both directions from boot reveals negotiation. Do not borrow a key from a different session.

The original implementation has additional bounds: length 255 conflicts with its sync handling and its encoder's wire index is 8-bit. The reference encoder rejects those cases; these are observed firmware limits, not universal E++ specifications.

## Negotiation and traffic

| Exchange | Meaning |
|---|---|
| `61` → `62` | Version/capability negotiation |
| Optional `64` → `05` | XOR-key negotiation |
| `70` → `71` | Live appliance TypeID |
| `01`, payload `4D 01` → `02`, payload starting `6D 01` | Status poll/reply |
| `06`, payload starting `6D 01` or model-compatible `7D 01` | Unsolicited/periodic attributes |
| `04`; `73` → `74` | Alarm report/query paths |
| `05` | Acknowledgement; preserves relevant request header |
| `F0` → `F1`; periodic `F7` | Module network status |
| `F2 00 00` → `F3`; `F4 00 00` → `F5` | Start/stop network setup |
| Empty `F8` → `05` | Locally adapted to open Wi-Fi setup, preserving pairing |

Setting commands use outer frame type `01` with the model's two-byte subcommand (`5Dxx`) and two-byte unsigned big-endian parameter. See the [complete control map](../esphome/control-map.json). An ACK acknowledges transport; it does not establish that the physical setting changed. Matching status feedback is needed.

`FC`/`FD` management polling is enabled only for the observed **E++ 2.18 / mode 1** capability combination. Validated correlated replies can trigger network setup. Repeated clear requests do not repeatedly erase preferences. `F9` resolved to an unsupported stub in this stock build, not a verified reboot mechanism. Full ESPHome factory reset is a separate explicit portal action.

Network reports distinguish unavailable router, connected router and active setup. They do not falsely claim a Haier cloud connection. MCU firmware-update commands (`E0` onward), vendor account operations and factory/test functions are not exposed.

## Model dictionaries and field extraction

The included [dryer dictionary](../research/models/dryer.json) and [washing-machine dictionary](../research/models/washer.json) are reference data from Haier's resource service. Their SHA256 values are respectively:

```text
23b6b428e140f8f3bc616c2071cd0c9677e07a99e8a8bac53a9d6be2c9fa2368
0da56b718453dd33e317956f203fe12be0cc1b3aa6ed5ccc2a6218e243a39828
```

Official source URLs: [dryer](https://resource.haigeek.com:443/download/resource/selfService/hardware/ugwfile/201c51890c31c308311100218001534700000000000000000000000000000040_20180607011746175.json), [washing machine](https://resource.haigeek.com:443/download/resource/selfService/hardware/ugwfile/201c51890c31c308050100218001530000000000000000000000000000040_20180801020253742.json).

The public SDK lookup endpoint is `https://standardcfm.haigeek.com/hardwareconfig/config/getDownUrlByFormat`; it takes `typeid`, `formatver=V3`, `servicename=SDK` and the published SDK service constant. The discovery route is documented in [haismart-local's extractor](https://github.com/enapt/haismart-local/blob/6e15b9c866de659661597dc1c0d8dbd74729b84b/packages/haismart-extractor/src/haismart_extractor/device_config.py). Endpoint availability is not a runtime dependency of this firmware.

Field offsets in our profiles start **after the two-byte status subcommand**. Vendor `startWord` is one-based, words are 16-bit big-endian, and a field crossing word boundaries extends towards earlier words as bit numbers increase. `eppValue` and `stdValue` are not necessarily equal. Switch polarity can be inverted; the drum-light mapping is an example. Scale/offset/range and feedback commands must come from the exact field, not similarly named properties in another model.

The model test compares every generated control's bit coordinates, value maps, command, scale/range and allowed feedback commands with these dictionaries. `7D01` is accepted only when the dictionary describes a compatible periodic field. Panel evidence overrides specific misleading vendor data: dryer Delay Start Remaining is raw minutes divided by 60, while its setter encoding remains independently unverified.

## Address-backed findings

Addresses refer to the original dryer active OTA2 image; file offset = address − `0x08000000`.

| Address | Recovered function/data |
|---|---|
| `0x0815ADC8` | Frame encoder |
| `0x0815AB4C` | Frame decoder |
| `0x0814FBE4` | CRC implementation |
| `0x0814FDE8` | CRC table |
| `0x081617FE` | Repeating-key XOR |
| `0x0815A0EC` | Key selection/announcement |
| `0x08161830` | Fixed XOR-key table |
| `0x081522A8` | `serial_init(...,23,18)` appliance UART |
| `0x08158DFE` | Start configuration handler |
| `0x08158E76` | Vendor clear/config handler adapted for Wi-Fi setup |
| `0x08158F68` | Management reply handling |

The optional [Unicorn oracle](../protocol/validate_against_firmware.py) compares the reference codec with the original ARM routines, bounded to known addresses and memory-only stubs. It requires the private reference image with SHA256 `032592cc10e25f7d5b1a46915275e150ff6fc2c54e6497acd3e23b675816fa90`; it is not useful with an arbitrary revision. The firmware is not distributed.

Cached TypeID records were found at `0x104000` and `0x1FE000`, TypeID offset `+0x2A8`, with MD5 checks. They helped locate dictionaries but were superseded by live `71` responses. Stock strings identify `R_4.1.00`, `e_3.0.03`, `UHOME_OVERSEAS_UWT`, and `uplugSDK1.2.1.100.70995` (2017). The washing-machine factory flash SHA256 was `d8cf8899439198d01145c4e85520cba53111ea4178687b5a6e29676f6bf914a7`.

Independent comparisons included [HaierProtocol](https://github.com/paveldn/HaierProtocol/blob/d3334a1be24da142dd7fb68c6d2abfd628bfaded/src/transport/haier_frame.cpp) and an [external commercial-machine startup capture](https://github.com/Ogawa-Kazuma/haier-decoder-1/blob/2656300c9dced1d4c0fecde1e0ef2ffe518ffc8b/startupMachine.txt). These support transport understanding, not compatibility of laundry field maps.

## Adding a profile

1. Audit hardware, supply and signal levels independently. Preserve two full original reads.
2. Capture both appliance UART directions from boot with separate receive inputs; the [passive ESP32 example](../esphome/passive-esp32.yaml) has no TX. Only connect a logger to an electrically appropriate isolated low-voltage setup.
3. Confirm transport, negotiated key and live TypeID. Fetch the exact model dictionary and record its source/hash.
4. Add a profile in [known-models.yaml](../esphome/packages/known-models.yaml). Start with read-only fields and conservative unknown-value handling. The YAML is the editable source; the JSON map is its review index, checked against the dictionaries.
5. Add extraction/encoding fixtures, then correlate each labelled panel change with raw/status history. Do not infer a programme name solely from a numeric standard code.
6. Enable only documented commands, test them individually on the physical appliance, and record the effect/feedback. Unknown models remain diagnostic-only.

On RTL8710BN, keep the UART receive-enable/idle-interrupt workaround, 1024-byte ring and guarded one-byte reads. They fixed genuine live reception failures and an interrupt/count race. Removing them because a host test passes can break the real UART.
