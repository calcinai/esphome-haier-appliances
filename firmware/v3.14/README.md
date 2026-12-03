# v3.14 firmware for the MK-QTWIFI-08(A)

This is the application installed on the Fisher & Paykel WH1260F1 washing machine and DH8060C1 dryer. Both reconnected to Home Assistant after encrypted OTA. The package includes the UF2, the two separately linked application images and their initialized RAM for verification.

From this directory, run `shasum -a 256 -c SHA256SUMS` on macOS or `sha256sum -c SHA256SUMS` on Linux. Use the UF2 with the project installer or encrypted OTA tool. See the [first-install guide](../../docs/flashing.md), [OTA instructions](../../docs/development.md#ota-updates) and [hardware validation](../../docs/validation.md).
