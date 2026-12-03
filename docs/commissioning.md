# Phone-only commissioning and resets

After first installation, install the module in its appliance and power normally. The generic firmware selects the model from a live E++ TypeID response. Open **F&P Appliance Setup** in the phone's Wi-Fi settings, stay connected if the phone warns there is no Internet, then visit **http://192.168.4.1/**.

1. The page generates a 32-byte random API key using the phone browser's WebCrypto random generator and displays it as **base64** (44 characters, normally ending in `=`).
2. Copy/save the key or download the recovery file. Confirm that you saved it. This is the key Home Assistant asks for; it is not your Wi-Fi password.
3. Choose a **2.4 GHz** network, or enter its SSID manually. Use **Refresh network list** if scanning is still in progress. Enter the Wi-Fi password and save.
4. Wait for the confirmation and reboot. The module joins the network; add the discovered ESPHome device in Home Assistant with the saved key. Native API uses TCP 6053.

The recovery file records the hostname/MAC and API/OTA key. Keep it private. No per-device key or Wi-Fi password is compiled into the generic image or saved in this repository. The module itself must retain its Wi-Fi credentials and key in flash to reconnect.

## What each reset does

| Action | Wi-Fi | API/OTA key | Firmware/profile definitions |
|---|---|---|---|
| Normal reboot or encrypted OTA update | Preserved | Preserved | Current/new image |
| `Wi-Fi Setup` in HA, or supported appliance Wi-Fi setup request | Opens setup to replace network details | Preserved; page does not reveal/reissue the existing key | Preserved |
| Full factory reset in setup page | Erased | Erased; next phone setup generates a new key | Preserved |
| Restore original factory flash from your backup | Returns backed-up factory data | ESPHome pairing removed | Original factory application |

To change networks, open setup from the appliance panel or HA's **Wi-Fi Setup** button. The precise panel button combination is appliance-specific; use its manual. The firmware supports the observed E++ setup requests, but this does not establish every model's physical button sequence. A Wi-Fi outage alone does not reopen an already-paired module's hotspot.

A full reset is available in the setup page under **Full factory reset**; type `RESET` to confirm. The module checks that preference erasure succeeded before rebooting. Rejoin the hotspot and save the new key during commissioning. Home Assistant then needs the new key too. If you lost the existing key, Wi-Fi-only setup cannot recover it: use a full reset and pair again.

## Open hotspot tradeoff

The hotspot is intentionally **open**, with no label password or computer needed. Anyone nearby who joins it during setup can attempt pairing or a factory reset. The portal uses HTTP; setup-session tokens, origin checks and POST-only actions help prevent stale/cross-site actions but do not authenticate physical ownership or encrypt radio traffic.

After saving Wi-Fi details, the module tries to join that network. If it cannot connect within one minute, it opens a ten-minute retry window. Rejoin the hotspot and correct the details using the same pairing key. A successful connection clears this pending state, including for modules changing networks. Existing paired modules keep their normal outage behaviour.

The setup window lasts 10 minutes. An expired session needs a fresh setup window and page reload. Successful setup closes the hotspot. Unpaired native API/OTA access is disabled; paired API and native OTA require the saved encryption key. There is no HTTP firmware upload handler or plaintext OTA fallback in this project.

## Troubleshooting

- **No hotspot:** wait for startup, check normal boot rather than ROM download mode, and check the power supply. Paired units need an explicit setup trigger; network failure alone does not enable setup.
- **No network list:** wait for scanning, tap Refresh, or enter the SSID. Realtek scans must finish before AP/station mode changes; the firmware defers those transitions.
- **“Setup session expired”:** reconnect to the active hotspot and reload. An earlier implementation failed to parse POST bodies; v3.9 includes that fix and session-race tests.
- **HA rejects the key:** paste the saved base64 text with no quotes or surrounding whitespace. A generic “Unable to connect” can also mean wrong IP, blocked TCP 6053, reboot or unavailable API; it does not prove a bad key. A full factory reset invalidates the previous key.
- **“Awaiting TypeID”:** Wi-Fi success does not establish appliance UART success. Reconnect the original appliance connector, enable panel Wi-Fi and reboot normally. See [Home Assistant diagnostics](home-assistant.md).
