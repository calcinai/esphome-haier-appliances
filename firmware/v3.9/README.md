# Tested v3.9 package

The UF2 is the exact application installed on both tested modules. The four `.bin` files support independent package verification; they are not factory flash dumps. See [the installation guide](../../docs/flashing.md) and [validation record](../../docs/validation.md).

Use `tools/install.py` for a first serial install or `tools/ota.py` for a later encrypted update. Never write the UF2 container directly as raw flash. The image has no compiled Wi-Fi credentials or device pairing key.

`SHA256SUMS` covers the UF2, slot/RAM artifacts and package audit. From this folder, use `shasum -a 256 -c SHA256SUMS` on macOS or `sha256sum -c SHA256SUMS` on Linux.
