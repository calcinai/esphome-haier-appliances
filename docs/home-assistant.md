# Home Assistant and Apple Home

Use Home Assistant's built-in **ESPHome** integration. No custom HA integration or cloud service is required. Auto-discovery should find the module; otherwise enter its current address, port 6053 and the key saved during [commissioning](commissioning.md).

## Names and organisation

The firmware uses short entity names such as `Programme`, `Running`, `Time Remaining` and `Drum Light`, without repeating “Washer” or “Dryer”. This follows normal [ESPHome friendly-name/entity conventions](https://esphome.io/changelog/2023.2.0/): the device supplies context. Rename the devices in HA to **Washing Machine** and **Dryer**, assign both to Laundry, and use a device or area card. New additions no longer require individually stripping appliance prefixes.

The exact live TypeID determines which profile is exposed before API discovery. A dryer does not expose washing-machine settings. Unknown/unconnected appliances expose diagnostics only. If a supported appliance identifies itself after discovery, the module carries that TypeID across one reboot to advertise its entities. Readings and commands still require a live matching appliance.

HA retains its own entity registry. Upgrading from older prefixed builds does not necessarily rename existing registry entries, and v3.9's standard entity hashes differ from those old names. If deleting/re-adding, first record automations, dashboards and HomeKit inclusion filters; then update references. The firmware cannot remove old HA registry entries for you.

## Useful main controls

Once paired, the ESPHome integration adds the controls below to the device page. The firmware supplies their names, ranges, choices and categories for the detected model. Dashboard cards and helpers are optional.

- **Start/Pause** works like the button on the appliance. Press it during a cycle to request a pause. When the panel reports paused or idle, pressing it requests start or resume and requires Remote Mode.
- **Cycle Status** shows the panel’s running bit. An inactive reading covers both paused and idle. If the reading is missing or stale, the button asks for fresh status and a new press.
- **Running** stays enabled as a diagnostic switch for HomeKit and automations that need explicit on and off actions. The **Run State** dropdown is enabled under Diagnostics for direct selection of Running or Paused / idle. ESPHome uses the Unicode fraction slash in the button’s default name, `Start⁄Pause`.
- **Programme:** panel-verified names, restricted to the 18 dryer or 15 washing-machine choices observed on these models.
- **Time Remaining / status:** choose the profile's useful values; keep raw codes and counters in diagnostics.
- **Drum Light**, **Buzzer Disabled**, and model-specific delay/temperature/spin/dryness settings as needed.

`Power` is hidden by default. Its vendor map exists, but its relationship to panel power and deep-off wake has not been established. Do not use it as a reliable master on/off control. `Paused / idle` cannot distinguish a pause, initial idle or finished cycle from the observed code alone. Optional zero/unknown values do not prove that a model implements a feature.

Remote command encoding and feedback handling are covered by tests; not every physical effect has been tested. Check [controls and confidence](controls.md) before enabling diagnostic controls. The controller never restores a previous control value on boot, reports an unconfirmed write as successful state, or automatically retries a setting command.

## Remote mode and remaining time

Both appliances expose `Remote Mode` as a sensor on the device page. Turn Remote on at the appliance before using `Running` or `Run State` to start or resume. A queued start needs a Remote report less than 15 seconds old. The module polls again when that report is stale. You can still see whether the machine is running and request a pause while Remote is off. The appliance decides whether to accept the pause and other settings.

The native ESPHome protocol has no runtime writable flag for an individual switch, select or number. Clearing its reported value makes it unknown in HA. To keep the value visible, use a read-only dashboard row for status and give the start and pause actions separate conditions.

| Dashboard action | When to show it |
|---|---|
| Start or resume | UART Connected is on, Running is off and Remote Mode is on |
| Request pause | UART Connected is on and Running is on. The appliance can still refuse a pause |
| Read programme, run state and time remaining | Keep these readings visible in every mode |

A [conditional card](https://www.home-assistant.io/dashboards/conditional/) can switch between an action and a read-only display. A [template helper](https://www.home-assistant.io/integrations/template/) with an availability condition can provide a separate control that also appears unavailable to automations.

Use `Last Command Result` to check a specific setting. Since v3.11 the module distinguishes an explicit Remote or door-related refusal, a timeout, and a value the panel did not confirm. The suffix `(Remote mode is off)` describes what the Remote sensor reported. Only an explicit Remote refusal identifies it as the reason for that attempt. Older versions recorded refusals and timeouts together. The model dictionaries list supported writes but do not supply a permission table for each programme and phase.

`Time Remaining` is the whole cycle duration left in minutes on either model. The washing machine sends hours and minutes together, so a panel reading of 1 h 05 min appears as 65 min. Update dashboards or automations that used the two old washing-machine sensors to use this entity.

The dryer’s Delay Start, Drying Time and Wrinkle Free Time setters and the washing machine’s Main Wash Time and Rinse Count setters are opt-in. The panel supplies no matching setpoint readback for them.

From v3.12, automations that set the washing machine’s spin speed or wash temperature should use `select.select_option` on **Spin Speed** or **Wash Temperature**, with labels such as `800 rpm` or `40 °C`. For the detergent and softener quantity controls, use `number.set_value` with an integer from 1 to 5. From v3.13, use the same number action for washing-machine **Soil Level** (0–3) and **Display Brightness Level** (1–3) on both appliances. HA assigns new entity IDs when a control changes domain.

## Washing-machine usage readings

On the tested WH1260F1, the wash counter advanced from 2,593 to 2,598 between 29 November and 3 December 2026. Archived and live `6D01` status replies contained the same four bytes, `00 02 B8 A9`, at attribute offsets 22–25. Haier’s scale gives 178,345 × 0.01 = 1,783.45 kWh. The cycle-energy and both water fields contained zero. The adjacent wash counter and dosing settings changed, and the dryer’s separate energy counter advanced during this period.

The [WH1260F1 dictionary](../research/models/washer.json) puts total electricity in words 12–13 for both polled `6D01` and periodic `7D01` reports. Its extended report also defines maximum motor power in watts, which cannot measure whole-appliance energy. An 85-second idle capture received only `6D01`. A capture through a complete wash, including the final transition, could show whether the washer populates the extended report differently. The same lifetime value came directly from the controller before and after the v3.12 Wi-Fi module update. A previously accumulated total that stopped updating would fit these observations. The available reports cannot identify when the controller recorded that number or why it keeps returning it.

The four washer usage readings are opt-in diagnostics. HA may retain older enabled settings after a firmware update. Use an independently metered washer supply if you need measured electricity use while investigating these fields.

## UART diagnostics

`UART Connected`, `Protocol Version`, `Detected Appliance Model`, `Valid Frames`, `Invalid Frames` and `Last Command Result` help separate network problems from appliance communication. `Raw Status`, `Raw Alarm`, `Last Packet` and `Device ID` are disabled by default to reduce noise.

With the appliance awake and Wi-Fi enabled, valid-frame counts should rise. A zero/stalled count is not an encryption-key issue. Inspect connector seating, normal boot, matching hardware pins and the receive-enable workaround. Two historic invalid frames seen at startup did not by themselves establish a broken parser; later final captures were clean. Avoid drawing conclusions from a single counter without its duration and traffic.

## Curated HomeKit Bridge exposure

Use Home Assistant's **HomeKit Bridge**, with an explicit include list. A useful starting set is **Running**, **Drum Light** and **Buzzer Disabled** for each appliance (six accessories total), then remove any you do not use. In Apple Home, keep both appliances in Laundry and name the switches clearly, for example “Dryer Running” and “Washing Machine Light”. `Buzzer Disabled` means on = muted; “Muted” is a clearer Apple Home accessory name.

Do not export every diagnostic, raw counter, numeric level or unknown capability. HomeKit Bridge does not provide a native washing-machine/dryer UI for arbitrary ESPHome selects and numbers; keep programme and detailed settings in HA. An old HA template that translated a start/pause switch to `Run State` is unnecessary once the native `Running` switch is used.

The repository supplies firmware and guidance, not a universal HA entity-ID list: HA creates IDs and retains local naming overrides. After firmware renaming or deleting/re-adding, verify the bridge's include list against the current registry and check the resulting accessories in Apple Home. The final v3.9 package validation did not independently re-audit a new user's bridge, room layout or automations.
