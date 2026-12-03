"""Reject malformed write maps before an image can be built."""
import importlib.util
from pathlib import Path
import copy
import esphome.config_validation as cv

path = Path(__file__).resolve().parents[1] / 'components/haier_appliance/__init__.py'
spec = importlib.util.spec_from_file_location('haier_appliance_schema_test', path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
base = dict(name='Test', command=0x5d04, min_value=0, max_value=24, step=0.5, scale=0.5)
module.NUMBER_CONTROL_SCHEMA(base)
bad = [dict(command=0xe0), dict(step=0), dict(scale=0), dict(min_value=25),
       dict(max_value=70000, scale=1), dict(value_map={0:1,1:1}), dict(step=float('nan')),
       dict(feedback=dict(offset=243,byte_count=2,shift=0,bit_count=16)),
       dict(feedback=dict(offset=0,byte_count=1,shift=7,bit_count=2))]
for patch in bad:
    value = copy.deepcopy(base); value.update(patch)
    try: module.NUMBER_CONTROL_SCHEMA(value)
    except cv.Invalid: pass
    else: raise AssertionError(f'Invalid control accepted: {patch}')
for config in [dict(mode='passive', enable_controls=True, profiles=[]),
               dict(mode='active', enable_controls=True, profiles=[])]:
    try: module.CONFIG_SCHEMA(config)
    except cv.Invalid: pass
    else: raise AssertionError('Controls accepted without live active profiles')
choice=dict(name='Programme',command=0x5d03,value_map={5:2,20:9},options={2:'Cotton',9:'Towels'})
validated=module.SELECT_CONTROL_SCHEMA(choice)
assert (validated['min_value'],validated['max_value'])==(2,9)
for options in ({}, {2:'Cotton'}, {2:'Same',9:'Same'}, {2:'Cotton',9:'Towels',10:'Extra'}, {2:'',9:'Towels'}):
    try: module.SELECT_CONTROL_SCHEMA({**choice,'options':options})
    except cv.Invalid: pass
    else: raise AssertionError(f'Invalid select accepted: {options}')
print('Control schema: 18 valid/invalid cases passed')

feedback=dict(offset=1,byte_count=1,shift=1,bit_count=1,status_commands=[0x6d01,0x7d01])
toggle=module.SWITCH_CONTROL_SCHEMA(dict(name='Running',command=0x5d02,value_map={0:0,1:1},feedback=feedback))
choice=module.SELECT_CONTROL_SCHEMA(dict(name='Run State',command=0x5d02,value_map={0:2,1:1},options={1:'Running',2:'Paused / idle'},feedback=feedback))
pair=dict(number_controls=[],switch_controls=[toggle],select_controls=[choice])
module._control_commands(pair)
for mutation in ('feedback', 'raw_values', 'third_control', 'same_kind', 'scale'):
    p=copy.deepcopy(pair)
    if mutation=='feedback': p['select_controls'][0]['feedback']['shift']=2
    elif mutation=='raw_values': p['select_controls'][0]['value_map']={1:1,2:2}
    elif mutation=='third_control': p['switch_controls'].append(copy.deepcopy(toggle))
    elif mutation=='same_kind': p['switch_controls'].append(copy.deepcopy(toggle));p['select_controls']=[]
    else: p['switch_controls'][0]['scale']=2
    try: module._control_commands(p)
    except cv.Invalid: pass
    else: raise AssertionError(f'Unsafe command alias accepted: {mutation}')
print('Switch/select alias schema: one valid pair and five conflicting cases passed')

# A press must follow exactly the unfiltered binary feedback used by its run switch.
run = dict(name='Running', internal=True, command=0x5d02, value_map={0:0, 1:1}, feedback=feedback,
           requires_remote_to_start=True, cycle_status={'name': 'Cycle Status'})
module.SWITCH_CONTROL_SCHEMA(run)
for invalid in ({'requires_remote_to_start': False}, {'value_map': {1:0, 0:1}},
                {'feedback': {**feedback, 'bit_count': 2}},
                {'cycle_status': {'name': 'Cycle Status', 'filters': [{'invert': None}]}}):
    try:
        module.SWITCH_CONTROL_SCHEMA({**run, **invalid})
    except cv.Invalid:
        pass
    else:
        raise AssertionError(f'Invalid cycle button feedback accepted: {invalid}')
