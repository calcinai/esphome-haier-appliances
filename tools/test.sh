#!/bin/sh
set -eu
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$repo"
export PLATFORMIO_CORE_DIR="$repo/.build/test-platformio"
py="$repo/.venv-build/bin/python"
export CXX=${CXX:-clang++}
"$py" tools/patch_ltchiptool.py
"$py" tools/generate_portal.py --check
sh esphome/tests/run.sh
for test in control_schema_test control_map_test panel_mapping_test profile_names_test provisioning_lifecycle_test; do
  "$py" "esphome/tests/$test.py"
done
"$py" esphome/tests/commissioning/run.py
node esphome/tests/commissioning/page_test.cjs
"$py" -m unittest discover -s protocol -p 'test_*.py' -v
"$py" -m unittest discover -s tests -p 'test_*.py' -v
"$py" tests/check_serial_timeout.py
for package in firmware/v*/*.uf2; do
  "$py" tools/check_ota_package.py "$package"
done
"$py" -m esphome config esphome/appliance-deployment.yaml >/dev/null
