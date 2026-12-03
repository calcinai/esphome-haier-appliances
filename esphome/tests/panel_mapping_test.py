"""Regression check against the 2026-11-29 panel/history correlations."""
import csv
import hashlib
import json
import math
from pathlib import Path

import yaml

root = Path(__file__).resolve().parents[1]
evidence = json.loads((root / 'panel-mappings.json').read_text())
profiles = yaml.safe_load((root / 'packages/known-models.yaml').read_text())['haier_appliance']['profiles']
correlations = list(csv.DictReader((root / 'programme-review/programme-correlation.csv').open()))
index = json.loads((root / 'control-map.json').read_text())['controls']
for profile in profiles:
    model = evidence['models'][profile['type_id']]
    prefix = 'Dryer' if 'dryer' in model['model'] else 'Washer'
    control = next(c for c in profile['select_controls'] if c['name'] == 'Programme')
    rows = [r for r in correlations if r['appliance'] == prefix]
    assert len(rows) == (18 if prefix == 'Dryer' else 15)
    assert {r['standard_code']: r['programme'] for r in rows} == model['programme_labels']
    for row in rows:
        standard, raw = int(row['standard_code']), int(row['wire_code'])
        assert control['options'][standard] == row['programme']
        assert control['value_map'][raw] == standard
        assert sum(v == standard for v in control['value_map'].values()) == 1
    assert set(control['options']) == {int(v) for v in model['programme_labels']}
    assert len(control['value_map']) == len(rows)
    run_select = next(c for c in profile['select_controls'] if c['name'] == 'Run State')
    run_switch = next(c for c in profile['switch_controls'] if c['name'] == 'Running')
    assert run_switch['command'] == run_select['command'] == (0x5D02 if prefix == 'Dryer' else 0x5D21)
    assert run_switch['feedback'] == run_select['feedback']
    assert run_switch['value_map'] == {1: 1, 0: 0}
    assert run_switch['restore_mode'] == 'DISABLED'
    assert not run_switch.get('disabled_by_default', False)
    assert run_switch['cycle_status']['name'] == 'Cycle Status'
    assert run_switch['entity_category'] == run_select['entity_category'] == 'diagnostic'
    assert not run_select.get('disabled_by_default', False)
    power = next(c for c in profile['switch_controls'] if c['name'] == 'Power')
    assert power['disabled_by_default'] and power['entity_category'] == 'diagnostic'
    record = next(c for c in index if c['type_id'] == profile['type_id'] and c['name'] == control['name'])
    assert record['options'] == {str(k): v for k, v in control['options'].items()}

dryer = profiles[0]
assert 'dryer' in dryer['model']
dryness = next(c for c in dryer['select_controls'] if c['name'] == 'Dryness Level')
assert dryness['options'] == {1: 'Damp', 2: 'Damp / Dry', 3: 'Dry', 4: 'Dry / Extra Dry', 5: 'Extra Dry'}
readonly = yaml.safe_load((root / 'packages/dh8060c1.yaml').read_text())['haier_appliance']
for profile in (dryer, readonly):
    field = next(f for f in profile['numeric_fields'] if f['name'] == 'Delay Start Remaining')
    assert field['status_commands'] == [0x6D01, 0x7D01]
    assert field['unit_of_measurement'] == 'h' and field['accuracy_decimals'] == 2
    for raw, hours, old_hours in [(15, .25, 7.5), (30, .5, 15), (720, 12, 360)]:
        payload = bytearray(54)
        payload[4:6] = raw.to_bytes(2, 'big')
        value = int.from_bytes(payload[field['offset']:field['offset'] + field['byte_count']], 'big')
        value = (value >> field.get('shift', 0)) & ((1 << field['bit_count']) - 1)
        assert math.isclose(value * field['scale'] + field.get('add', 0), hours)

# These other time fields have different encodings; do not propagate the correction.
wrinkle = next(f for f in dryer['numeric_fields'] if f['name'] == 'Remaining Wrinkle Free Time')
assert wrinkle['scale'] == .5
setter = next(c for c in dryer['number_controls'] if c['name'] == 'Delay Start')
assert setter['command'] == 0x5D04 and setter['scale'] == .5 and 'feedback' not in setter
print('Panel regression passed: 33 programme labels, inverse wire maps, five dryness labels, three delay fixtures in both packages')


washer = profiles[1]
time_fields = {f['name']: f for f in washer['numeric_fields']}
assert not {'Remaining Time Hours', 'Remaining Time Minutes'} & time_fields.keys()
remaining = time_fields['Time Remaining']
assert (remaining['offset'], remaining['byte_count'], remaining['bit_count']) == (7, 2, 16)
assert remaining['status_commands'] == [0x6D01, 0x7D01] and remaining['unit_of_measurement'] == 'min'
assert remaining['filters'] == [{'lambda': 'return haier_appliance::washer_remaining_minutes(x);'}]
# Attribute bytes returned by the WH1260F1. A changing wash count and dosing
# levels on opposite sides of the meter block independently anchor its offsets.
for prefix, count, detergent in [
    ("15000e0100010500370e001e0a2100000000000000000002b8a9010303", 2593, 3),
    ("11000e0007e00500100b00220a2500000000000000000002b8a9010503", 2597, 5),
    ("15000e0100010500370b00230a2600000000000000000002b8a9010303", 2598, 3),
]:
    data = bytes.fromhex(prefix)
    expected = {'Total Wash Cycles': count, 'Cycle Water': 0, 'Total Water': 0,
                'Cycle Energy': 0, 'Total Energy': 1783.45, 'Detergent Quantity Level': detergent}
    for name, value in expected.items():
        field = time_fields[name]
        assert field['status_commands'] == [0x6d01, 0x7d01]
        start = field['offset']
        raw = int.from_bytes(data[start:start + field['byte_count']], 'big')
        assert math.isclose(raw * field.get('scale', 1) + field.get('add', 0), value)
for name in ('Cycle Water', 'Total Water', 'Cycle Energy', 'Total Energy'):
    field = time_fields[name]
    assert field['disabled_by_default'] and field['entity_category'] == 'diagnostic'
    assert field['device_class'] == ('water' if 'Water' in name else 'energy')
for profile in profiles:
    remote = next(f for f in profile['binary_fields'] if f['name'] == 'Remote Mode')
    assert not remote.get('disabled_by_default') and not remote.get('entity_category')
    assert profile['remote_mode_id'] == remote['id']
    for kind in ('number_controls', 'switch_controls', 'select_controls'):
        for control in profile[kind]:
            assert control.get('requires_remote_to_start', False) == (control['name'] in ('Running', 'Run State'))
