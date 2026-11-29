import logging

import esphome.codegen as cg
from esphome.components import web_server_base, wifi
from esphome.components.web_server_base import CONF_WEB_SERVER_BASE_ID
from esphome.components.wifi import DOMAIN as WIFI_DOMAIN
import esphome.config_validation as cv
from esphome.const import (
    CONF_AP,
    CONF_COMPRESSION,
    CONF_ID,
    PLATFORM_BK72XX,
    PLATFORM_ESP32,
    PLATFORM_ESP8266,
    PLATFORM_LN882X,
    PLATFORM_RP2,
    PLATFORM_RTL87XX,
)
from esphome.core import CORE, coroutine_with_priority
from esphome.coroutine import CoroPriority
import esphome.final_validate as fv
from esphome.types import ConfigType

_LOGGER = logging.getLogger(__name__)


def AUTO_LOAD() -> list[str]:
    auto_load = ["web_server_base"]  # Local: open Wi-Fi setup must not expose firmware upload.
    if CORE.is_esp32:
        auto_load.append("socket")
    return auto_load


DEPENDENCIES = ["wifi", "api"]
CODEOWNERS = ["@esphome/core"]
DOMAIN = "captive_portal"

captive_portal_ns = cg.esphome_ns.namespace("captive_portal")
CaptivePortal = captive_portal_ns.class_("CaptivePortal", cg.Component)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(CaptivePortal),
            cv.GenerateID(CONF_WEB_SERVER_BASE_ID): cv.use_id(
                web_server_base.WebServerBase
            ),
            cv.Optional(CONF_COMPRESSION, default="gzip"): cv.one_of("gzip"),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on([PLATFORM_RTL87XX]),
)


def _final_validate(config: ConfigType) -> None:
    full_config = fv.full_config.get()
    from esphome.const import __version__
    if __version__ != "2026.11.1":
        raise cv.Invalid("The local captive portal requires ESPHome 2026.11.1 exactly")
    api_conf = full_config.get("api", {})
    if "encryption" not in api_conf or api_conf["encryption"].get("key"):
        raise cv.Invalid("Phone commissioning requires api: encryption: {} with no compiled key")
    native_ota = [item for item in full_config.get("ota", []) if item.get("platform") == "esphome"]
    if len(native_ota) != 1 or "password" in native_ota[0] or "encryption" in native_ota[0]:
        raise cv.Invalid("Phone commissioning requires one native esphome OTA block with no password/key; it enforces encryption using the runtime key")
    if any(item.get("platform") == "web_server" for item in full_config.get("ota", [])):
        raise cv.Invalid("The open setup portal forbids the web_server OTA upload platform")
    wifi_conf = full_config.get(WIFI_DOMAIN)
    if wifi_conf and (wifi_conf.get("ssid") or wifi_conf.get("networks")):
        raise cv.Invalid("Phone commissioning stores Wi-Fi on the device; remove YAML station credentials")

    if wifi_conf is None:
        # This shouldn't happen due to DEPENDENCIES = ["wifi"], but check anyway
        raise cv.Invalid("Captive portal requires the wifi component to be configured")

    if CONF_AP not in wifi_conf:
        _LOGGER.warning(
            "Captive portal is enabled but no WiFi AP is configured. "
            "The captive portal will not be accessible. "
            "Add 'ap:' to your WiFi configuration to enable the captive portal."
        )

    web_server_base.consume_captive_dns_sockets(config, DOMAIN)


FINAL_VALIDATE_SCHEMA = _final_validate


@coroutine_with_priority(CoroPriority.CAPTIVE_PORTAL)
async def to_code(config: ConfigType) -> None:
    paren = await cg.get_variable(config[CONF_WEB_SERVER_BASE_ID])

    var = cg.new_Pvariable(config[CONF_ID], paren)
    await cg.register_component(var, config)
    ota_config = next(item for item in CORE.config["ota"] if item["platform"] == "esphome")
    cg.add(var.set_ota(await cg.get_variable(ota_config[CONF_ID])))
    # Upstream runtime-key OTA offers encryption; this portal requires it even
    # though no key exists at compile time. Safe mode loads the same saved key.
    cg.add_define("USE_OTA_ENCRYPTION_REQUIRED")
    cg.add_define("USE_CAPTIVE_PORTAL")
    # The portal reads wifi scan results from the web server task; this makes the
    # wifi component guard them with a lock on multi-threaded platforms.
    wifi.request_wifi_scan_results_lock()

    if config[CONF_COMPRESSION] == "gzip":
        cg.add_define("USE_CAPTIVE_PORTAL_GZIP")

    web_server_base.add_captive_dns_library()
