# Controls and programme names

There are 43 control representations for 41 distinct commands: `Running` and `Run State` share one command per model. The Start/Pause button uses that same command in the direction selected by current panel feedback. The vendor command maps and inverse value maps are tested; this is not a claim that all physical write effects have been exercised. Status values require compatible feedback, and unsupported values remain unknown.

`Running` on means start/resume; off means pause. Raw 1 maps to on and raw 0 to off. The corresponding standard run enum is 1 = Running, 2 = Paused / idle. `Power` is diagnostic/disabled by default: reliable wake/deep-off behaviour is unverified.

A supported command is queued only for a matching live model and working UART. Commands are serialized and never blindly retried. An ACK alone does not publish a successful setting; `Last Command Result` describes the result. There is no boot-time restoration of setting commands.

## DH8060C1 dryer

| Setting | Command | Initially enabled | Status feedback |
|---|---|---|---|
| User Prompts | `5D0E` | No | `6D01`, `7D01` |
| Cycle Information | `5D0F` | No | `6D01`, `7D01` |
| Drum Light | `5D0D` | Yes | `6D01`, `7D01` |
| Run State | `5D02` | Yes | `6D01`, `7D01` |
| Running | `5D02` | Yes | `6D01`, `7D01` |
| Power | `5D01` | No | `6D01`, `7D01` |
| Programme | `5D03` | Yes | `6D01`, `7D01` |
| Dryness Level | `5D06` | Yes | `6D01`, `7D01` |
| Temperature Level | `5D07` | No | `6D01`, `7D01` |
| Dry Reminder | `5D08` | No | `6D01`, `7D01` |
| Buzzer Disabled | `5D0B` | Yes | `6D01`, `7D01` |
| Display Brightness Level | `5D0C` | Yes | `6D01`, `7D01` |
| Delay Start | `5D04` | No | No mapped readback |
| Drying Time | `5D05` | No | No mapped readback |
| Wrinkle Free Time | `5D09` | No | No mapped readback |
| Standby Time | `5D10` | No | No mapped readback |

### Programme mapping

These labels were correlated with the physical panel and HA history. Standard codes are schema values; wire codes are the actual setter/readback enum. The washing-machine values demonstrate why these cannot be treated interchangeably.

| Programme | Standard code | Wire code |
|---|---:|---:|
| Everyday | 1 | 1 |
| Heavy | 2 | 2 |
| Delicate | 3 | 3 |
| Easy Iron | 4 | 4 |
| Bulky | 5 | 5 |
| Sports | 6 | 6 |
| Wool | 7 | 7 |
| Sheets | 8 | 8 |
| Towels | 9 | 9 |
| Cool Air | 10 | 10 |
| Time Dry | 11 | 11 |
| Rack Dry | 12 | 12 |
| Freshen | 13 | 13 |
| Jeans | 20 | 20 |
| Ultra Delicate | 25 | 25 |
| Outdoor | 26 | 26 |
| Soft Toys | 27 | 27 |
| Warm Up | 28 | 28 |

## WH1260F1 washing machine

**Wash Temperature** offers Cold, 30 °C, 40 °C, 60 °C and 90 °C. The washer reports zero for Cold and whole degrees for the other settings. **Spin Speed** offers No Spin, 500, 800, 1100 and 1400 rpm. No Spin skips the final spin. The selected programme can restrict the available speeds. The `5D19` payload encodes rpm divided by ten. [WH1260F1 user guide, p. 25](https://media.flixcar.com/f360cdn/Fisherpaykel-3792441027-429988a-nz-au-front-loading-clothes-washer-wh1260f1-user-guide.pdf#page=27)

**Detergent Quantity Level** and **Softener Quantity Level** use sliders from 1 to 5 in whole steps. Both show the level reported by the appliance. Soil Level uses a slider from 0 to 3. Both models display brightness levels 1 to 3 and encode them as 0 to 2 on the wire.

| Setting | Command | Initially enabled | Status feedback |
|---|---|---|---|
| Programme | `5D03` | Yes | `6D01`, `7D01` |
| Dry Mode | `5D1C` | No | `6D01`, `7D01` |
| Drum Light | `5D29` | Yes | `6D01`, `7D01` |
| Cycle Information | `5D2D` | No | `6D01`, `7D01` |
| User Prompts | `5D2C` | No | `6D01`, `7D01` |
| Buzzer Disabled | `5D2A` | Yes | `6D01`, `7D01` |
| Automatic Softener | `5D30` | Yes | `6D01`, `7D01` |
| Automatic Detergent | `5D2F` | Yes | `6D01`, `7D01` |
| Run State | `5D21` | Yes | `6D01`, `7D01` |
| Running | `5D21` | Yes | `6D01`, `7D01` |
| Power | `5D01` | No | `6D01`, `7D01` |
| Favourite Option | `5D2E` | Yes | `6D01`, `7D01` |
| Display Brightness Level | `5D2B` | Yes | `6D01`, `7D01` |
| Detergent Quantity Level | `5D27` | Yes | `6D01`, `7D01` |
| Softener Quantity Level | `5D28` | Yes | `6D01`, `7D01` |
| Soak Time | `5D33` | Yes | `6D01`, `7D01` |
| Wash Temperature | `5D07` | Yes | `6D01`, `7D01` |
| Spin Speed | `5D19` | Yes | `6D01`, `7D01` |
| Soil Level | `5D37` | Yes | `6D01`, `7D01` |
| Wrinkle Free | `5D32` | Yes | `6D01`, `7D01` |
| Extra Rinse | `5D35` | Yes | `6D01`, `7D01` |
| Eco | `5D34` | Yes | `6D01`, `7D01` |
| Prewash | `5D36` | Yes | `6D01`, `7D01` |
| Intelligent Wash | `5D31` | Yes | `6D01`, `7D01` |
| Main Wash Time | `5D08` | No | No mapped readback |
| Rinse Count | `5D10` | No | No mapped readback |
| Standby Time | `5D1F` | No | No mapped readback |

### Programme mapping

These labels were correlated with the physical panel and HA history. Standard codes are schema values; wire codes are the actual setter/readback enum. The washing-machine values demonstrate why these cannot be treated interchangeably.

| Programme | Standard code | Wire code |
|---|---:|---:|
| Drum Clean | 3 | 13 |
| Quick 15 | 4 | 15 |
| Rinse | 5 | 27 |
| Spin | 6 | 28 |
| Cottons | 10 | 1 |
| Wool | 17 | 10 |
| Quick 30 | 19 | 16 |
| Heavy | 20 | 17 |
| Sports | 21 | 18 |
| Everyday | 23 | 21 |
| Delicate | 24 | 22 |
| Allergy | 49 | 49 |
| Towels | 58 | 58 |
| Easy Iron | 60 | 60 |
| Bulky | 61 | 61 |

## Interpretation limits

- Dryer dryness levels: 1 Damp, 2 Damp / Dry, 3 Dry, 4 Dry / Extra Dry, 5 Extra Dry. Timed programmes can report values outside that enum.
- Dryer Delay Start Remaining is raw minutes ÷ 60 hours: raw 15 → 0.25 h, 30 → 0.5 h, 720 → 12 h. This observed readback correction does **not** establish setter `5D04` encoding. Its vendor scale remains 0.5 and it has no mapped readback.
- Other time fields have different encodings; Remaining Wrinkle Free Time retains its own 0.5 scale.
- Optional levels, door polarity, detergent fields, finish detection and deep-off behaviour need individual physical checks. Generic schema fields may remain zero/unknown on this appliance.
- Diagnostic controls are hidden by default to avoid presenting unverified capabilities as everyday settings. Exposing a setting is not proof that the appliance accepts it in every programme or panel state.

Exact ranges, options, transforms and feedback bit coordinates are in [control-map.json](../esphome/control-map.json) and [known-models.yaml](../esphome/packages/known-models.yaml). The latter is the executable configuration.
