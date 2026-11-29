"""Verify an idle appliance and upload over encrypted native OTA; never save its key."""
import argparse
import asyncio
import base64
import getpass
import hashlib
from pathlib import Path
import sys
from aioesphomeapi import APIClient
from esphome.espota2 import ProbeResult, probe_ota_key, run_ota
from check_ota_package import check_package


def require(condition, message):
    if not condition: raise ValueError(message)


async def preflight(host, key, mac):
    client = APIClient(host, 6053, None, noise_psk=key)
    try:
        await asyncio.wait_for(client.connect(login=True), 20)
        info = await client.device_info()
        require(info.mac_address.lower() == mac.lower(), 'Unexpected target MAC')
        require(info.project_name == 'local.fisher_paykel_appliance', 'Unexpected firmware project')
        entities, _ = await client.list_entities_services()
        # ESPHome keys are unique within an entity type, not across all types.
        def identity(obj, suffix): return type(obj).__name__.removesuffix(suffix), obj.key
        watched = {identity(e, 'Info'): e.name for e in entities if e.name in ('Run State', 'UART Connected')}
        states = {}
        def receive(state):
            name = watched.get(identity(state, 'State'))
            if name:
                states[name] = None if getattr(state, 'missing_state', False) else state.state
        client.subscribe_states(receive)
        await asyncio.sleep(5)
        require(states.get('UART Connected') is True and states.get('Run State') == 'Paused / idle',
                'Appliance is not confirmed connected and idle; stop its cycle and retry')
        print(f'Verified {info.name}, version {info.project_version}, idle')
    finally:
        await client.disconnect()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('uf2', type=Path)
    p.add_argument('--sha256', required=True)
    p.add_argument('--host', required=True)
    p.add_argument('--mac', required=True)
    p.add_argument('--upload', action='store_true', help='Without this, only perform preflight')
    a = p.parse_args()
    require(hashlib.sha256(a.uf2.read_bytes()).hexdigest() == a.sha256.lower(), 'Image SHA256 mismatch')
    check_package(a.uf2)  # Requires the four matching linked-image/RAM artifacts beside the UF2.
    require(sys.stdin.isatty(), 'Run in a terminal for hidden key entry')
    key = getpass.getpass('Home Assistant/API key (hidden, not saved): ').strip()
    require(len(base64.b64decode(key, validate=True)) == 32, 'Expected a base64 32-byte key')
    asyncio.run(preflight(a.host, key, a.mac))
    require(probe_ota_key(a.host, 8892, key, timeout=15) == ProbeResult.ACCEPTED, 'Encrypted OTA authentication failed')
    if not a.upload:
        print('Preflight passed; add --upload to install'); return
    code, _ = run_ota(a.host, 8892, None, a.uf2, noise_psk=key,
                      plaintext_fallback=False, allow_plaintext_upload=False)
    if not code: print('Upload accepted. Wait for reboot, then verify the new version in Home Assistant.')
    raise SystemExit(code)

if __name__ == '__main__': main()
