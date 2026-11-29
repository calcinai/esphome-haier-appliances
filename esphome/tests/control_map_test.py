"""Check generated controls against the two exact vendor dictionaries, offline."""
import json
from pathlib import Path

import yaml

outputs = Path(__file__).resolve().parents[2]
profiles = yaml.safe_load((outputs / 'esphome/packages/known-models.yaml').read_text())['haier_appliance']['profiles']
sources = {
    '201c51890c31c308311100218001534700000000000000000000000000000040':
        outputs / 'research/models/dryer.json',
    '201c51890c31c308050100218001530000000000000000000000000000000040':
        outputs / 'research/models/washer.json',
}
index = json.loads((outputs / 'esphome/control-map.json').read_text())['controls']
panel_models = json.loads((outputs / 'esphome/panel-mappings.json').read_text())['models']
checked = 0
periodic = 0
for profile in profiles:
    model = json.loads(sources[profile['type_id']].read_text())
    properties = {int(f['eppCmd'], 16): f for f in model['Property'] if f.get('writable') and f.get('eppCmd')}
    for kind in ('number_controls', 'switch_controls', 'select_controls'):
        for control in profile[kind]:
            f = properties[control['command']]
            assert (f['frameType'], f['paramLen']) == (1, 2), control['name']
            variants = f['variants']
            if isinstance(variants, list):
                expected_map = {v['eppValue']: v['stdValue'] for v in variants}
                if f['name'] in {'dryCycle', 'laundryCycle'}:
                    allowed = {int(v) for v in panel_models[profile['type_id']]['programme_labels']}
                    expected_map = {k:v for k,v in expected_map.items() if v in allowed}
                elif f['name'] == 'runningMode' and kind == 'switch_controls':
                    expected_map = {k: int(v == 1) for k,v in expected_map.items()}
                    assert control['restore_mode'] == 'DISABLED'
                assert control['value_map'] == expected_map, control['name']
            else:
                assert (control.get('scale', 1), control.get('add', 0)) == (variants.get('k', 1), variants.get('c', 0))
                assert (control['min_value'], control['max_value'], control['step']) == (
                    variants['minValue'], variants['maxValue'], variants['step'])
            fb = control.get('feedback')
            if fb:
                # Compare every bit's byte/bit coordinate; vendor words count backwards
                # as bit positions extend across 16-bit words, while C++ reads big-endian.
                vendor = [(2 * (f['startWord'] - (f['startBit'] + i) // 16 - 1)
                           + (0 if (f['startBit'] + i) % 16 >= 8 else 1),
                           (f['startBit'] + i) % 8) for i in range(f['length'])]
                generated = [(fb['offset'] + fb['byte_count'] - 1 - (fb['shift'] + i) // 8,
                              (fb['shift'] + i) % 8) for i in range(fb['bit_count'])]
                assert vendor == generated, control['name']
                expected = {int(f['statusCmd'], 16)}
                for b in model['Bigdata']:
                    if b['name'] == f['name'] and all(b[k] == f[k] for k in ('startWord', 'startBit', 'length', 'variants')):
                        expected.add(int(b['statusCmd'], 16))
                assert set(fb['status_commands']) == expected, control['name']
                periodic += 0x7D01 in expected
            entry = next(c for c in index if c['type_id'] == profile['type_id'] and c['name'] == control['name'])
            assert entry['feedback'] == fb, control['name']
            checked += 1
print(f'Vendor control maps passed: {checked} controls; {periodic} readbacks include exact 7D01 feedback')
