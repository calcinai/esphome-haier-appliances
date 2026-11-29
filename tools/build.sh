#!/bin/sh
set -eu
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$repo"
# Use one project-local cache, including LibreTiny's separate Python packer.
export PLATFORMIO_CORE_DIR="$repo/.build/platformio"
export ESPHOME_PLATFORMIO_CCACHE_DIR="$repo/.build/ccache"
python_bin=${PYTHON:-python3}
"$python_bin" -c 'import sys; assert (3, 12) <= sys.version_info[:2] < (3, 16), "Use Python 3.12–3.15"'
if [ ! -x .venv-build/bin/python ]; then "$python_bin" -m venv .venv-build; fi
.venv-build/bin/python -m pip install -r requirements-build.txt -r requirements-flash.txt
.venv-build/bin/python tools/patch_ltchiptool.py
# ESPHome heals a new/Python-changed cache by deleting penv. Do that BEFORE
# creating and patching LibreTiny's packer, otherwise the first build loses it.
.venv-build/bin/python -c 'from esphome.platformio.toolchain import heal_platformio_python_env; heal_platformio_python_env()'
packer="$PLATFORMIO_CORE_DIR/penv/.libretiny"
if [ ! -x "$packer/bin/python" ]; then .venv-build/bin/python -m venv "$packer"; fi
"$packer/bin/python" -m pip install -r requirements-flash.txt
"$packer/bin/python" tools/patch_ltchiptool.py
.venv-build/bin/python -m esphome compile esphome/appliance-deployment.yaml
.venv-build/bin/python tools/check_ota_package.py .build/appliance/.pioenvs/fpa-appliance/firmware.uf2 --output .build/package-audit.json
