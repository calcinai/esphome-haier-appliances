# Hardware and physical connections

The tested module is **Haier MK-QTWIFI-08(A)**, Fisher & Paykel part **0024000461**, labelled “WIFI MODULE-461”. ROM reads identified RTL8710BN/AmebaZ, chip ID `FF`, flash JEDEC `C8 40 15` (2 MiB). A generic `RTL8195A` boot banner alone is not reliable chip identification.

## Actual module photographs

Front, with the appliance connector and RF shield:

![Front of the tested module](images/module-front.jpg)

Reverse, with the pad labels visible; antenna end at the top:

![Reverse of the tested module showing labelled pads](images/module-rear.jpg)

These are the owner's original module photographs recovered from the earlier chat, not generated PCB illustrations. The label's MAC/QR is a unit identifier, not a model compatibility test.

## Physical connection schematic

![Bench wiring, rear-side orientation](images/bench-wiring.svg)

The diagram follows the rear photograph and is not to scale. Use the printed pad names to identify connections; verify orientation on your own board revision.

| Module pad | Connect to | Purpose |
|---|---|---|
| `LOG_U_OUT` | USB serial **RX/RXD** | Diagnostic output and ROM TX2 |
| `LOG_U_IN` | USB serial **TX/TXD**, 3.3 V logic | Diagnostic input and ROM RX2 |
| `GND` | Adapter ground and supply negative | Common signal reference |
| `VIN` | Regulated **5 V** supply | Module power input |
| `LOG_U_OUT` → `GND` temporarily | Jumper, only during power-up | Enter ROM download mode; release after power-up |
| `TXD1`, `RXD1` | Leave disconnected on the bench | Appliance UART, not the flashing console |
| `BOOT`, `KEY`, `SWD_CLK`, `SWD_DATA`, `NC` | Leave disconnected | Not needed by the verified procedure |

**Module power is 5 V; UART signalling is 3.3 V.** Do not drive the UART pins with 5 V or RS-232 levels. An adapter's “5 V” power selection does not establish its TX logic voltage. The Haier-authored [MK-QTWIFI-08(A) manual](https://manuals.plus/m/44ff030b8cc63ce685cfe54f3ef055b758b372498a8becd7b5aef686edc61393) specifies 5 V ±10% input. Choose a stable regulated supply; our work did not establish a universal adapter current rating.

Unplug the appliance before removing or refitting its module. Perform USB/bench work with the original appliance connector disconnected. The verified setup uses one module power source and common ground; avoid feeding the board from both an external supply and adapter VCC. Leave DTR/RTS disconnected.

## UARTs and ROM entry

| Interface | Chip pins | Settings |
|---|---|---|
| LOG / UART2 | PA30 TX, PA29 RX | Application log: 115200, 8N1 |
| ROM download | Same LOG pads | Initial handshake: **1,500,000 baud**; verified bulk transfer: **115200** |
| Appliance / UART0 | PA23 TX, PA18 RX | **9600, 8N1**, no flow control |

The successful ROM entry sequence was: power off, temporarily connect `LOG_U_OUT` to GND, power on, then remove the jumper. Keep normal RX/TX/GND connections in place. **Do not leave the output grounded while transferring.** The exposed `BOOT` pad was not used or validated. [LibreTiny's AmebaZ guide](https://docs.libretiny.eu/docs/platform/realtek-ambz/) describes the TX2 strapping method.

A CP2102 on macOS worked here, including the 1.5 Mbaud handshake. That is evidence for this adapter, not every CP2102 clone or driver. Bulk transfer at 460800 lost data; 115200 produced two matching backups, about 3.2 minutes per 2 MiB read. If the ROM handshake cannot be established, use an adapter known to handle 1.5 Mbaud rather than repeatedly trying writes. A Raspberry Pi was discussed but was not used or validated.

For normal boot logs, omit the ROM-entry jumper and disconnect the adapter TX/DTR/RTS. Start the receive-only capture before a normal power cycle. See [flashing](flashing.md).
