# ESPHome Haier Appliances

Local Home Assistant integration for appliances using the Haier E++ serial protocol, including the original Realtek Wi-Fi module. No Haier cloud account or phone app is required after conversion.

**Working profiles: Fisher & Paykel WH1260F1 washing machine and DH8060C1 dryer.** The same firmware identifies the connected appliance at boot and exposes its profile. Programme names were checked against the physical panels and Home Assistant history. Other models are research candidates, not supported by default.

The name is broader than laundry because the transport is reusable. Appliance-specific decoding and commands still require an exact model dictionary and validation. This is not a universal Haier firmware image.

## How this came about

F&P promised an app when I bought these machines, then eventually told me they weren't going to make one. I'd already spent some time reverse engineering the factory firmware and got as far as commissioning the washing machine and dryer and pointing them at a different cloud/MQTT host. Certificate pinning was where I got stuck. I tried a few things after the eMudhra leaks too, but could never get either machine to actually do anything through it.

Most of the replacement firmware here was done with Codex. It did most of the protocol work and coding. I did the wiring, tested it on the machines, went through all the programmes, and kept pointing out things that were wrong or annoying in Home Assistant.

## What is included

- ESPHome external component: E++ framing, CRC/XOR negotiation, live TypeID detection, model-specific sensors and controls.
- The tested **v3.14** UF2, both linked OTA images, source, pinned build dependencies and packaging checks.
- Open-hotspot phone commissioning, per-device API/OTA encryption keys, Wi-Fi setup that preserves pairing, and full factory reset that creates a new pairing on the next setup.
- Module photographs, labelled wiring diagram, double-read factory backups, a guarded first-install tool and factory restoration.
- Vendor dictionaries, programme/command maps, protocol notes and offline regression tests.

## Start here

1. Check [compatibility](docs/compatibility.md). The supplied UF2 is for **MK-QTWIFI-08(A), RTL8710BN, 2 MiB**, with the audited stock bootloader/layout.
2. Read [hardware and wiring](docs/hardware.md), then [backup, flash and recovery](docs/flashing.md). Disconnect the module from the appliance before attaching bench power or USB serial.
3. Install the [v3.14 package](firmware/v3.14/) using the guarded installer. A UF2 is a container; do not write it as raw flash bytes or replace the bootloader.
4. Refit the module, then use the [phone commissioning guide](docs/commissioning.md).
5. Add ESPHome to Home Assistant and optionally curate [Apple Home exposure](docs/home-assistant.md).

For source builds or YAML profile changes, see [building and testing](docs/development.md). For a new model, start with [protocol and model development](docs/protocol.md).

## What works, and what still needs testing

Both appliances booted the same v3.14 image and reconnected to Home Assistant. The firmware supplies the Start⁄Pause button, cycle status, diagnostic Run State dropdown and model-specific controls. The washing machine offers panel-matched temperature and spin speed choices. [Validation record](docs/validation.md).

The current source adds a **Start/Pause** button and read-only **Cycle Status**. The **Running** switch still provides explicit on and off actions for HomeKit and automations. Its command encoding is documented and tested offline; physical effects of remote controls have not all been exercised. Controls use appliance feedback rather than optimistic state. `Power` is diagnostic and disabled by default because wake/power semantics remain unverified. “Paused / idle” is deliberately not presented as a proven finished-cycle state.

The open setup hotspot accepts the risk of a nearby person pairing or resetting the module during its setup window. Normal API and OTA connections require the saved encryption key. This is a community reverse-engineering project, not an official Fisher & Paykel or Haier product.

## Documentation

| Topic | Guide |
|---|---|
| Module photos, pad labels and physical connections | [Hardware](docs/hardware.md) |
| USB adapter, backup, first flash, failure recovery | [Flashing](docs/flashing.md) |
| Phone-only setup, pairing keys and resets | [Commissioning](docs/commissioning.md) |
| HA entity names, useful settings and Apple Home | [Home Assistant](docs/home-assistant.md) |
| Tested hardware versus possible model support | [Compatibility](docs/compatibility.md) |
| All writable settings and programme codes | [Controls](docs/controls.md) |
| Frame format, negotiation, dictionaries, new profiles | [Protocol](docs/protocol.md) |
| Build, tests, patches and contribution workflow | [Development](docs/development.md) |
| Evidence, milestones and remaining limitations | [Validation](docs/validation.md) |
| Sources and third-party licensing | [Notices](NOTICE.md) |

Project code is GPL-3.0; vendored files and reference dictionaries retain their own terms. See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md). Factory firmware dumps, eFuse backups, Wi-Fi credentials and pairing keys are deliberately excluded.
