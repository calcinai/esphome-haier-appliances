# Home Assistant and Apple Home

Use Home Assistant's built-in **ESPHome** integration. No custom HA integration or cloud service is required. Auto-discovery should find the module; otherwise enter its current address, port 6053 and the key saved during [commissioning](commissioning.md).

## Names and organisation

The firmware uses short entity names such as `Programme`, `Running`, `Time Remaining` and `Drum Light`, without repeating “Washer” or “Dryer”. This follows normal [ESPHome friendly-name/entity conventions](https://esphome.io/changelog/2023.2.0/): the device supplies context. Rename the devices in HA to **Washing Machine** and **Dryer**, assign both to Laundry, and use a device or area card. New additions no longer require individually stripping appliance prefixes.

The exact live TypeID determines which profile is exposed before API discovery. A dryer does not expose washing-machine settings. Unknown/unconnected appliances expose diagnostics only. Reboot normally after moving a module to another appliance so identification can precede discovery.

HA retains its own entity registry. Upgrading from older prefixed builds does not necessarily rename existing registry entries, and v3.9's standard entity hashes differ from those old names. If deleting/re-adding, first record automations, dashboards and HomeKit inclusion filters; then update references. The firmware cannot remove old HA registry entries for you.

## Useful main controls

- **Running:** on starts/resumes, off pauses. This is a switch representation of the same command as `Run State`; showing both is usually redundant.
- **Programme:** panel-verified names, restricted to the 18 dryer or 15 washing-machine choices observed on these models.
- **Time Remaining / status:** choose the profile's useful values; keep raw codes and counters in diagnostics.
- **Drum Light**, **Buzzer Disabled**, and model-specific delay/temperature/spin/dryness settings as needed.

`Power` is hidden by default. Its vendor map exists, but its relationship to panel power and deep-off wake has not been established. Do not use it as a reliable master on/off control. `Paused / idle` cannot distinguish a pause, initial idle or finished cycle from the observed code alone. Optional zero/unknown values do not prove that a model implements a feature.

Remote command encoding and feedback handling are covered by tests; not every physical effect has been tested. Check [controls and confidence](controls.md) before enabling diagnostic controls. The controller never restores a previous control value on boot, reports an unconfirmed write as successful state, or automatically retries a setting command.

## UART diagnostics

`UART Connected`, `Protocol Version`, `Detected Appliance Model`, `Valid Frames`, `Invalid Frames` and `Last Command Result` help separate network problems from appliance communication. `Raw Status`, `Raw Alarm`, `Last Packet` and `Device ID` are disabled by default to reduce noise.

With the appliance awake and Wi-Fi enabled, valid-frame counts should rise. A zero/stalled count is not an encryption-key issue. Inspect connector seating, normal boot, matching hardware pins and the receive-enable workaround. Two historic invalid frames seen at startup did not by themselves establish a broken parser; later final captures were clean. Avoid drawing conclusions from a single counter without its duration and traffic.

## Curated HomeKit Bridge exposure

Use Home Assistant's **HomeKit Bridge**, with an explicit include list. A useful starting set is **Running**, **Drum Light** and **Buzzer Disabled** for each appliance (six accessories total), then remove any you do not use. In Apple Home, keep both appliances in Laundry and name the switches clearly, for example “Dryer Running” and “Washing Machine Light”. `Buzzer Disabled` means on = muted; “Muted” is a clearer Apple Home accessory name.

Do not export every diagnostic, raw counter, numeric level or unknown capability. HomeKit Bridge does not provide a native washing-machine/dryer UI for arbitrary ESPHome selects and numbers; keep programme and detailed settings in HA. An old HA template that translated a start/pause switch to `Run State` is unnecessary once the native `Running` switch is used.

The repository supplies firmware and guidance, not a universal HA entity-ID list: HA creates IDs and retains local naming overrides. After firmware renaming or deleting/re-adding, verify the bridge's include list against the current registry and check the resulting accessories in Apple Home. The final v3.9 package validation did not independently re-audit a new user's bridge, room layout or automations.
