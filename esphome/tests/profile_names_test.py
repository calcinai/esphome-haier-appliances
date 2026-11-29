"""Check normal ESPHome names in mutually exclusive appliance profiles."""
import copy
import importlib.util
from pathlib import Path

import esphome.config_validation as cv
from esphome.core import CORE
from esphome.components import sensor

path = Path(__file__).resolve().parents[1] / 'components/haier_appliance/__init__.py'
spec = importlib.util.spec_from_file_location('profile_names', path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
CORE.reset()
CORE.friendly_name = 'Appliance'

def profile(identity='11', **extra):
    return module.PROFILE_SCHEMA(dict(type_id=identity * 32, model='Test appliance', **extra))

first = profile(numeric_fields=[dict(name='Time Remaining', offset=0)])
second = profile('22', numeric_fields=[dict(name='Time Remaining', offset=2)])
for p in (first, second):
    assert p['numeric_fields'][0]['internal'] is True
    assert p['numeric_fields'][0]['_profile_internal'] is False
    before = copy.deepcopy(CORE.unique_ids)
    module._profile_names(p)
    assert CORE.unique_ids == before

hidden = profile(numeric_fields=[dict(name='Private Value', offset=0, internal=True)])
assert hidden['numeric_fields'][0]['_profile_internal'] is True
module._profile_names(hidden)

def reject(p):
    before = copy.deepcopy(CORE.unique_ids)
    try:
        module._profile_names(p)
    except cv.Invalid:
        pass
    else:
        raise AssertionError('Duplicate exposed entity accepted')
    assert CORE.unique_ids == before, 'Validation leaked profile names into the shared registry'

for other in ['Time Remaining', 'time remaining']:
    reject(profile(numeric_fields=[dict(name='Time Remaining', offset=0), dict(name=other, offset=1)]))

# Shared entities from other components must still be protected from collisions.
shared = sensor.sensor_schema()(dict(name='Valid Frames'))
reject(profile(numeric_fields=[dict(name='valid frames', offset=0)]))

hidden_duplicate = profile(numeric_fields=[dict(name='Valid Frames', offset=0, internal=True)])
module._profile_names(hidden_duplicate)
print('Profile names passed: exclusive profiles, internal defaults, exact/sanitized/shared collisions and registry restoration')
