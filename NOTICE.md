# Sources and third-party notices

Original project code, documentation and the physical wiring schematic are provided under GPL-3.0 (see [LICENSE](LICENSE)). The module photographs were supplied by the project owner for this documentation. Product names and trademarks belong to their respective owners; no affiliation or endorsement is implied.

## ESPHome

The vendored `esphome/deployment_components/wifi` and `captive_portal` trees originate from **ESPHome 2026.11.1**, with local changes. Their original notices, upstream file hashes and patches are retained. ESPHome's C/C++ runtime is **GPLv3**, while Python and other portions use **MIT**. The complete upstream dual-licence text is included in each vendored directory. Local files are the authoritative implementation; the patch files are complete diffs against the pinned upstream.

- [ESPHome source at 2026.11.1](https://github.com/esphome/esphome/tree/2026.11.1)
- [Wi-Fi upstream](https://github.com/esphome/esphome/tree/2026.11.1/esphome/components/wifi)
- [Captive portal upstream](https://github.com/esphome/esphome/tree/2026.11.1/esphome/components/captive_portal)

The release UF2 links ESPHome, LibreTiny, the Realtek framework and their dependencies. Their source and licence notices are obtained by the pinned build configuration. The project's GPL does not relicense vendor SDK or other third-party files. The complete project source accompanying the image is in this repository; dependencies retain their upstream terms.

## LibreTiny, ltchiptool and framework

- [LibreTiny v1.14.0](https://github.com/libretiny-eu/libretiny/tree/v1.14.0), platform commit `c81bc9cef83ffd42fcffce32b8b08793b2400b9f`.
- [ltchiptool 4.15.0](https://github.com/libretiny-eu/ltchiptool/tree/v4.15.0); four small patches are included, with complete-file digest verification after application.
- [Realtek Ameba1 framework](https://github.com/libretiny-eu/framework-realtek-amb1/tree/v2022.06.21), selected by the pinned LibreTiny platform.
- [AmebaZ platform documentation](https://docs.libretiny.eu/docs/platform/realtek-ambz/) and [exact board definition](https://docs.libretiny.eu/boards/generic-rtl8710bn-2mb-788k/).

## Reference dictionaries and independent research

`research/models/*.json` are Haier-authored protocol dictionaries, included as unmodified reference data with source URLs/hashes in [protocol.md](docs/protocol.md). They are not project-authored code and are not relicensed by this repository. The additional catalogue is a research index, not a support claim.

Independent work consulted:

- [haismart-local dictionary lookup](https://github.com/enapt/haismart-local/blob/6e15b9c866de659661597dc1c0d8dbd74729b84b/packages/haismart-extractor/src/haismart_extractor/device_config.py)
- [HaierProtocol transport](https://github.com/paveldn/HaierProtocol/blob/d3334a1be24da142dd7fb68c6d2abfd628bfaded/src/transport/haier_frame.cpp)
- [Public appliance startup capture](https://github.com/Ogawa-Kazuma/haier-decoder-1/blob/2656300c9dced1d4c0fecde1e0ef2ffe518ffc8b/startupMachine.txt)
- [F&P DH8060C/DH9060C dryer user guide](https://www.fisherpaykel.com/download/user-guide/Laundry/Dry/Dryers/428174C-heat-pump-dryer-user-guide-DH8060C-DH9060C.pdf)
- [Haier-authored MK-QTWIFI-08(A) manual, hosted mirror](https://manuals.plus/m/44ff030b8cc63ce685cfe54f3ef055b758b372498a8becd7b5aef686edc61393)

No original appliance firmware image, eFuse data, personal HA history, video, network credentials or API encryption keys are distributed. Protocol addresses, hashes and derived mappings document the evidence without distributing a unit's factory dump.
