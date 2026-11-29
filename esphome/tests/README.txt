Offline tests for the actual component and commissioning code.
Run tools/test.sh from the repository root after preparing .venv-build.

The host runtime covers transport negotiation, CRC/XOR framing, bounds,
management/setup requests, live TypeID/profile selection, field extraction,
serialized controls, no optimistic state/write retries, and interrupt-safe RX.
Platform fakes model queues/time/preferences; they do not establish physical
UART timing or appliance command effects. ASan/UBSan check memory/UB paths.

Python schema/map tests validate the complete two-model configuration against
Haier dictionaries and the 33 observed programme names. Portal C++ and Node
checks cover key persistence/rotation, POST/session/origin validation, replay,
storage errors, page generation and setup transitions. Wi-Fi lifecycle tests
exercise 22 transition cases with actual methods and mocked radio/preferences.

field_profile_vectors.inc contains synthetic DH8060C1 extraction vectors from
the dictionary with SHA256
23b6b428e140f8f3bc616c2071cd0c9677e07a99e8a8bac53a9d6be2c9fa2368.
Additional runtime profiles are synthetic fixtures for model gating. Exact
washing-machine and dryer command maps are checked separately in Python.
Numeric sensor values use ESPHome floats; very large integer counters can lose
individual increments. Build validation and physical checks remain separate.
