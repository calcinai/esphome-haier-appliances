# Compatibility

Hardware compatibility, serial-protocol compatibility and a useful model profile are three separate requirements.

| Target | Evidence | Supported scope |
|---|---|---|
| F&P DH8060C1 dryer, MK-QTWIFI-08(A) | Original backup, live TypeID/status, panel/history programme correlation, v3.14 boot, native API and UART verification | Included dryer profile; physical write effects still need broader testing |
| F&P WH1260F1 washing machine, MK-QTWIFI-08(A) | Separate original backup, live TypeID/status, panel/history programme correlation, v3.14 boot, native API and UART verification | Included washing-machine profile; physical write effects still need broader testing |
| Same module in another appliance | Possible identical hardware; appliance schema unknown | Only if the hardware/layout audit passes; unknown TypeID exposes diagnostics, not guessed settings |
| Other RTL8710BN/BX boards | LibreTiny platform support exists | Requires board/pins/flash/bootloader audit and a suitable build; do not reuse this UF2 blindly |
| External ESP32 listener | Portable transport/component and passive dual-RX YAML provided | Research aid; not the replacement-module binary or phone-commissioning implementation |
| Other Haier-family brands/appliances | Shared ownership or similar Wi-Fi module is insufficient | Unverified until exact transport and model evidence exists |
| Haier air conditioners | Separate upstream ESPHome Haier climate implementation exists | Use the relevant upstream integration; these laundry profiles do not describe AC controls |

## Exact supported live TypeIDs

```text
DH8060C1
201c51890c31c308311100218001534700000000000000000000000000000040

WH1260F1
201c51890c31c308050100218001530000000000000000000000000000040
```

The profile comes from a live appliance response to command `70`/`71`. A module sticker identifies its radio hardware, not the attached appliance. Cached factory flash TypeID records are useful research evidence but can be stale. The generic image contains both profiles; changing YAML and rebuilding is the supported way to add another profile. There is no arbitrary online profile download or user-selected binary mode.

The radio module was initially described inconsistently as coming from a washer or dryer. Live identification resolved this: the first module was the DH8060C1 dryer, the second WH1260F1. Their stock application code matched despite different device-specific flash data. This is why model names are not hardwired to a particular module MAC.

## Candidate models and extension

[Catalogue metadata](../research/catalogue-index.csv) records additional Haier model dictionaries found during research, including domestic washing machines and a commercial-machine capture. These are **research leads, not enabled or tested profiles**. Dictionary availability establishes a possible mapping source, not physical compatibility or trustworthy programme labels. Historical `unverified` notes in the catalogue describe the point of discovery; the two validated profiles are documented above.

To extend support, verify electrical levels and the E++ transport, capture both serial directions from startup, obtain the exact live TypeID, locate its official dictionary, and validate decoding against labelled panel changes. Start passively, add synthetic regression fixtures, then test individual reversible commands with someone at the appliance. Preserve unsupported raw values as diagnostics rather than assigning plausible names. See [protocol](protocol.md).

Primary platform references: [LibreTiny AmebaZ](https://docs.libretiny.eu/docs/platform/realtek-ambz/), [the exact 2 MiB/788 KiB-slot board](https://docs.libretiny.eu/boards/generic-rtl8710bn-2mb-788k/), and [ESPHome LibreTiny](https://esphome.io/components/libretiny/). Board support alone does not validate this project's stock-bootloader migration.
