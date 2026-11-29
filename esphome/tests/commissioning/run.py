"""Compile the actual portal against platform fakes; no device access."""
from pathlib import Path
import subprocess,tempfile
import esphome
root=Path(__file__).resolve().parents[2]
upstream=Path(esphome.__file__).parent
source=root/'deployment_components/captive_portal'
tests=Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='fpa-commissioning-') as folder:
    folder=Path(folder)
    headers=['core/defines.h','core/component.h','core/helpers.h','core/preferences.h','core/log.h','core/application.h','core/string_ref.h','components/api/api_server.h','components/web_server_base/web_server_base.h','components/web_server_base/captive_dns.h','components/wifi/scan_list.h','components/wifi/wifi_component.h','components/libretiny/preferences.h']
    for header in headers:
        path=folder/'esphome'/header;path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text('#pragma once\n#include "platform.h"\n')
    binary=folder/'test'
    subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(folder),'-I'+str(tests),'-I'+str(source),str(upstream/'components/web_server_base/origin.cpp'),str(source/'captive_portal.cpp'),str(tests/'runtime_test.cpp'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
