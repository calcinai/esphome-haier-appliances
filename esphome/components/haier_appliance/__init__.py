"""Haier E++ transport with exact-TypeID profiles and bounded controls."""

import math
import re

import esphome.codegen as cg
from esphome.components import binary_sensor, sensor, text_sensor, uart, number, switch, select
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_INTERNAL,
    CONF_NAME,
    CONF_MODE,
    CONF_TX_PIN,
    CONF_UART_ID,
    DEVICE_CLASS_CONNECTIVITY,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_TOTAL_INCREASING,
)
import esphome.final_validate as fv
from esphome.core import CORE
from esphome.core.entity_helpers import entity_duplicate_validator

DEPENDENCIES = ["uart"]
AUTO_LOAD = ["binary_sensor", "sensor", "text_sensor", "number", "switch", "select"]

haier_appliance_ns = cg.esphome_ns.namespace("haier_appliance")
HaierAppliance = haier_appliance_ns.class_("HaierAppliance", cg.Component, uart.UARTDevice)
HaierNumber = haier_appliance_ns.class_("HaierNumber", number.Number)
HaierSwitch = haier_appliance_ns.class_("HaierSwitch", switch.Switch)
HaierSelect = haier_appliance_ns.class_("HaierSelect", select.Select)

CONF_POLL_INTERVAL = "poll_interval"
CONF_RESPONSE_TIMEOUT = "response_timeout"
CONF_CONNECTED = "connected"
CONF_MODULE_UART_ID = "module_uart_id"
TEXT_SENSORS = ("raw_status", "raw_alarm", "last_packet", "device_id", "protocol_version", "detected_model", "control_status")
COUNTERS = ("valid_frames", "invalid_frames")

CONF_EXPECTED_TYPE_ID = "expected_type_id"
CONF_NUMERIC_FIELDS = "numeric_fields"
CONF_BINARY_FIELDS = "binary_fields"
CONF_PROFILES = "profiles"


def _finite_number(value):
    value = cv.float_(value)
    if not math.isfinite(value):
        raise cv.Invalid("field numbers must be finite")
    return value


def _type_id(value):
    value = cv.string_strict(value)
    if re.fullmatch(r"[0-9a-fA-F]{64}", value) is None:
        raise cv.Invalid("expected_type_id must contain exactly 64 hexadecimal characters")
    return value.lower()


def _field_limits(config):
    bits = config.get("bit_count", 1)
    if config["shift"] + bits > config["byte_count"] * 8:
        raise cv.Invalid("shift + bit_count exceeds byte_count * 8")
    if config["offset"] + config["byte_count"] > 244:
        raise cv.Invalid("field extends beyond the maximum attribute payload (244 bytes)")
    for raw in config.get("value_map", {}):
        if raw > (1 << bits) - 1:
            raise cv.Invalid("value_map key exceeds the field bit_count")
    commands = config["status_commands"]
    if len(commands) != len(set(commands)):
        raise cv.Invalid("status_commands must not contain duplicates")
    return config


EXTRACTION_SCHEMA = cv.Schema(
    {
        cv.Required("offset"): cv.int_range(min=0, max=243),
        cv.Optional("byte_count", default=1): cv.int_range(min=1, max=4),
        cv.Optional("shift", default=0): cv.int_range(min=0, max=31),
        cv.Optional("status_commands", default=[0x6D01]): cv.All(
            cv.ensure_list(cv.hex_uint16_t), cv.Length(min=1)
        ),
    }
)
NUMERIC_FIELD_SCHEMA = cv.All(
    sensor.sensor_schema(accuracy_decimals=0).extend(EXTRACTION_SCHEMA).extend(
        {
            cv.Optional("bit_count", default=8): cv.int_range(min=1, max=32),
            cv.Optional("scale", default=1): _finite_number,
            cv.Optional("add", default=0): _finite_number,
            cv.Optional("value_map", default={}): cv.Schema(
                {cv.hex_uint32_t: _finite_number}
            ),
        }
    ),
    _field_limits,
)
BINARY_FIELD_SCHEMA = cv.All(
    binary_sensor.binary_sensor_schema().extend(EXTRACTION_SCHEMA).extend(
        {cv.Optional("inverted", default=False): cv.boolean}
    ),
    _field_limits,
)

def _control_limits(config):
    lo, hi, step = config.get("min_value", 0), config.get("max_value", 1), config.get("step", 1)
    if lo > hi or step <= 0 or config["scale"] <= 0:
        raise cv.Invalid("control range, step and scale must be valid")
    mapping = config["value_map"]
    if mapping:
        if len(set(mapping.values())) != len(mapping):
            raise cv.Invalid("control value_map must be reversible")
        if any(v < lo or v > hi or abs((v-lo)/step-round((v-lo)/step)) > 0.001 for v in mapping.values()):
            raise cv.Invalid("control value_map values must fit its range and step")
    elif any((v-config["add"])/config["scale"] < 0 or (v-config["add"])/config["scale"] > 65535
             for v in (lo,hi)):
        raise cv.Invalid("control range exceeds its two-byte wire value")
    if not 0x5D01 <= config["command"] <= 0x5DFF:
        raise cv.Invalid("only mapped 5Dxx two-byte setters are supported")
    return config

CONTROL_SCHEMA = cv.Schema({
    cv.Optional("requires_remote_to_start", default=False): cv.boolean,
    cv.Required("command"): cv.hex_uint16_t,
    cv.Optional("scale", default=1): _finite_number,
    cv.Optional("add", default=0): _finite_number,
    cv.Optional("value_map", default={}): cv.Schema({cv.hex_uint16_t: _finite_number}),
    cv.Optional("feedback"): cv.All(EXTRACTION_SCHEMA.extend({
        cv.Required("bit_count"): cv.int_range(min=1,max=32),
    }), _field_limits),
})
NUMBER_CONTROL_SCHEMA = cv.All(number.number_schema(HaierNumber).extend(CONTROL_SCHEMA).extend({
    cv.Required("min_value"): _finite_number,
    cv.Required("max_value"): _finite_number,
    cv.Required("step"): _finite_number,
}), _control_limits)

def _select_limits(config):
    options = config["options"]
    if not options or len(set(options.values())) != len(options):
        raise cv.Invalid("select labels must be nonempty and distinct")
    if set(options) != set(config["value_map"].values()):
        raise cv.Invalid("select options must cover exactly the mapped standard values")
    config.update(min_value=min(options), max_value=max(options), step=1)
    return _control_limits(config)

SELECT_CONTROL_SCHEMA = cv.All(select.select_schema(HaierSelect).extend(CONTROL_SCHEMA).extend({
    cv.Required("options"): cv.Schema({cv.int_: cv.All(cv.string_strict, cv.Length(min=1, max=64))}),
}), _select_limits)

def _profile_entity(schema):
    def validate(config):
        internal = cv.boolean(config.get(CONF_INTERNAL, False))
        # Mutually exclusive profiles start internal; only the detected one is exposed.
        result = schema({**config, CONF_INTERNAL: True})
        result['_profile_internal'] = internal
        return result
    return validate


def _cycle_switch(config):
    if "cycle_status" in config and config["cycle_status"].get("filters"):
        raise cv.Invalid("cycle_status drives Start/Pause and must use unfiltered panel feedback")
    if "cycle_status" in config and (
        not config["requires_remote_to_start"] or config.get("feedback", {}).get("bit_count") != 1
        or config["value_map"] != {0: 0, 1: 1}
    ):
        raise cv.Invalid("cycle_status requires a Remote-gated run switch with direct one-bit feedback")
    return config


SWITCH_CONTROL_SCHEMA = cv.All(switch.switch_schema(HaierSwitch, block_inverted=True,
    default_restore_mode="DISABLED").extend(CONTROL_SCHEMA).extend({
        cv.Optional("cycle_status"): _profile_entity(binary_sensor.binary_sensor_schema(device_class="running")),
    }), _control_limits, _cycle_switch)


PROFILE_SCHEMA = cv.Schema({
    cv.Optional("remote_mode_id"): cv.use_id(binary_sensor.BinarySensor),
    cv.Required("type_id"): _type_id,
    cv.Required("model"): cv.All(cv.string_strict, cv.Length(min=1, max=64)),
    cv.Optional(CONF_NUMERIC_FIELDS, default=[]): cv.ensure_list(_profile_entity(NUMERIC_FIELD_SCHEMA)),
    cv.Optional(CONF_BINARY_FIELDS, default=[]): cv.ensure_list(_profile_entity(BINARY_FIELD_SCHEMA)),
    cv.Optional("number_controls", default=[]): cv.ensure_list(_profile_entity(NUMBER_CONTROL_SCHEMA)),
    cv.Optional("switch_controls", default=[]): cv.ensure_list(_profile_entity(SWITCH_CONTROL_SCHEMA)),
    cv.Optional("select_controls", default=[]): cv.ensure_list(_profile_entity(SELECT_CONTROL_SCHEMA)),
})


def _profile_names(profile):
    # Apply ESPHome's own name/key checks to each possible exposed inventory.
    # Other components are already in the registry; profiles are mutually exclusive.
    groups = {
        'sensor': profile[CONF_NUMERIC_FIELDS],
        'binary_sensor': profile[CONF_BINARY_FIELDS] + [
            c['cycle_status'] for c in profile['switch_controls'] if 'cycle_status' in c
        ],
        'number': profile['number_controls'],
        'switch': profile['switch_controls'],
        'select': profile['select_controls'],
    }
    shared_names = CORE.unique_ids.copy()
    try:
        for domain, entities in groups.items():
            validate = entity_duplicate_validator(domain)
            for entity in entities:
                internal = entity['_profile_internal']
                if not internal and not entity.get(CONF_NAME):
                    raise cv.Invalid('exposed profile entities require a nonempty name')
                validate({**entity, CONF_INTERNAL: internal})
    finally:
        CORE.unique_ids = shared_names


def _control_commands(profile):
    if sum("cycle_status" in c for c in profile["switch_controls"]) > 1:
        raise cv.Invalid("only one switch per profile may supply cycle_status")
    commands = {}
    for kind in ('number_controls', 'switch_controls', 'select_controls'):
        for control in profile[kind]:
            if control.get('requires_remote_to_start') and 'remote_mode_id' not in profile:
                raise cv.Invalid('requires_remote_to_start needs a remote_mode_id for this profile')
            commands.setdefault(control['command'], []).append((kind, control))
    for group in commands.values():
        if len(group) == 1:
            continue
        # One boolean toggle may share a two-state select's exact wire command
        # and feedback. This preserves existing HA helpers while adding a toggle.
        if len(group) != 2 or {kind for kind, _ in group} != {'switch_controls', 'select_controls'}:
            raise cv.Invalid('duplicate commands require one matching switch/select pair')
        (_, toggle), (_, choice) = group
        if (not toggle.get('feedback') or toggle['feedback'] != choice.get('feedback')
                or toggle.get('requires_remote_to_start', False) != choice.get('requires_remote_to_start', False)
                or len(toggle['value_map']) != 2
                or set(toggle['value_map'].values()) != {0, 1}
                or set(toggle['value_map']) != set(choice['value_map'])
                or any(c['scale'] != 1 or c['add'] != 0 for _, c in group)):
            raise cv.Invalid('switch/select aliases must share two raw values and identical unscaled feedback')


def _profile_requirements(config):
    profiles = config[CONF_PROFILES]
    if profiles:
        if (config[CONF_NUMERIC_FIELDS] or config[CONF_BINARY_FIELDS]
                or CONF_EXPECTED_TYPE_ID in config):
            raise cv.Invalid("profiles cannot be mixed with legacy root fields/expected_type_id")
        identities = [profile["type_id"] for profile in profiles]
        if len(identities) != len(set(identities)):
            raise cv.Invalid("profiles must have distinct type_id values")
        for profile in profiles:
            _control_commands(profile)
    elif (config[CONF_NUMERIC_FIELDS] or config[CONF_BINARY_FIELDS]) and CONF_EXPECTED_TYPE_ID not in config:
        raise cv.Invalid("decoded fields require expected_type_id for an explicit appliance profile")
    if config["enable_controls"] and (not profiles or config[CONF_MODE] != "active"):
        raise cv.Invalid("controls require active mode and live TypeID profiles")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HaierAppliance),
            cv.Optional(CONF_MODE, default="passive"): cv.one_of(
                "passive", "active", lower=True
            ),
            cv.Optional(CONF_MODULE_UART_ID): cv.use_id(uart.UARTComponent),
            cv.Optional(CONF_EXPECTED_TYPE_ID): _type_id,
            cv.Optional("enable_controls", default=False): cv.boolean,
            cv.Optional(CONF_PROFILES, default=[]): cv.All(
                cv.ensure_list(PROFILE_SCHEMA), cv.Length(max=65535)
            ),
            cv.Optional(CONF_NUMERIC_FIELDS, default=[]): cv.ensure_list(NUMERIC_FIELD_SCHEMA),
            cv.Optional(CONF_BINARY_FIELDS, default=[]): cv.ensure_list(BINARY_FIELD_SCHEMA),
            cv.Optional(CONF_POLL_INTERVAL, default="10s"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(seconds=1)),
            ),
            cv.Optional(CONF_RESPONSE_TIMEOUT, default="500ms"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(milliseconds=100)),
            ),
            cv.Optional(CONF_CONNECTED): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            **{
                cv.Optional(key): text_sensor.text_sensor_schema(
                    entity_category=ENTITY_CATEGORY_DIAGNOSTIC
                )
                for key in TEXT_SENSORS
            },
            **{
                cv.Optional(key): sensor.sensor_schema(
                    accuracy_decimals=0,
                    state_class=STATE_CLASS_TOTAL_INCREASING,
                    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                )
                for key in COUNTERS
            },
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA),
    _profile_requirements,
)


def _final_validate(config):
    for profile in config[CONF_PROFILES]:
        _profile_names(profile)
    active = config[CONF_MODE] == "active"
    if active and CONF_MODULE_UART_ID in config:
        raise cv.Invalid("module_uart_id is only allowed in passive mode")
    if CONF_MODULE_UART_ID in config and str(config[CONF_MODULE_UART_ID]) == str(
        config[CONF_UART_ID]
    ):
        raise cv.Invalid("module_uart_id must refer to a different UART from uart_id")
    uart.final_validate_device_schema(
        "haier_appliance",
        baud_rate=9600,
        data_bits=8,
        parity="NONE",
        stop_bits=1,
        require_rx=True,
        require_tx=active,
    )(config)
    if not active:
        buses = [CONF_UART_ID]
        if CONF_MODULE_UART_ID in config:
            uart.final_validate_device_schema(
                "haier_appliance module observer",
                uart_bus=CONF_MODULE_UART_ID,
                baud_rate=9600,
                data_bits=8,
                parity="NONE",
                stop_bits=1,
                require_rx=True,
            )(config)
            buses.append(CONF_MODULE_UART_ID)
        for bus in buses:
            cv.Schema(
                {cv.Required(bus): fv.id_declaration_match_schema(_receive_only)},
                extra=cv.ALLOW_EXTRA,
            )(config)
    return config


def _receive_only(config):
    if CONF_TX_PIN in config:
        raise cv.Invalid("passive haier_appliance UARTs must not declare tx_pin")
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_mode_active(config[CONF_MODE] == "active"))
    cg.add(var.set_poll_interval(config[CONF_POLL_INTERVAL].total_milliseconds))
    cg.add(var.set_response_timeout(config[CONF_RESPONSE_TIMEOUT].total_milliseconds))
    if CONF_MODULE_UART_ID in config:
        module_uart = await cg.get_variable(config[CONF_MODULE_UART_ID])
        cg.add(var.set_module_uart(module_uart))
    for key in TEXT_SENSORS:
        if key in config:
            entity = await text_sensor.new_text_sensor(config[key])
            cg.add(getattr(var, f"set_{key}")(entity))
    for key in COUNTERS:
        if key in config:
            entity = await sensor.new_sensor(config[key])
            cg.add(getattr(var, f"set_{key}")(entity))
    if CONF_CONNECTED in config:
        entity = await binary_sensor.new_binary_sensor(config[CONF_CONNECTED])
        cg.add(var.set_connected(entity))

    if CONF_EXPECTED_TYPE_ID in config:
        cg.add(var.set_expected_type_id(config[CONF_EXPECTED_TYPE_ID]))
    cg.add(var.set_auto_detect_profile(bool(config[CONF_PROFILES])))
    await _add_fields(var, config)
    for index, profile in enumerate(config[CONF_PROFILES]):
        cg.add(var.add_profile(index, profile["type_id"], profile["model"]))
        await _add_fields(var, profile, index)
        if config["enable_controls"]:
            await _add_controls(var, profile, index)


async def _add_controls(var, profile, index):
    remote = await cg.get_variable(profile["remote_mode_id"]) if "remote_mode_id" in profile else cg.nullptr
    for kind in ("number_controls", "switch_controls", "select_controls"):
        for control in profile[kind]:
            if kind == "number_controls":
                entity = await number.new_number(control, min_value=control["min_value"],
                    max_value=control["max_value"], step=control["step"])
            elif kind == "switch_controls":
                entity = await switch.new_switch(control)
            else:
                entity = await select.new_select(control, options=list(control["options"].values()))
                cg.add(entity.set_values(cg.ArrayInitializer(*control["options"].keys())))
            feedback = control.get("feedback", {})
            mapping = cg.ArrayInitializer(*(cg.ArrayInitializer(raw, value)
                for raw, value in control["value_map"].items()))
            cycle_status = cg.nullptr
            if "cycle_status" in control:
                status_config = control["cycle_status"]
                cycle_status = await binary_sensor.new_binary_sensor(status_config)
                cg.add(var.add_binary_field(cycle_status, feedback["offset"], feedback["byte_count"],
                    feedback["shift"], False, cg.ArrayInitializer(*feedback["status_commands"]),
                    index, status_config["_profile_internal"]))
            cg.add(var.add_control(entity, control["name"], index, control["command"],
                control.get("min_value", 0), control.get("max_value", 1), control.get("step", 1),
                control["scale"], control["add"], mapping, feedback.get("offset", 0),
                feedback.get("byte_count", 0), feedback.get("shift", 0), feedback.get("bit_count", 0),
                cg.ArrayInitializer(*feedback.get("status_commands", [])), control['_profile_internal'],
                remote, control['requires_remote_to_start'], cycle_status))


async def _add_fields(var, config, profile_index=None):
    for field in config[CONF_NUMERIC_FIELDS]:
        entity = await sensor.new_sensor(field)
        mappings = cg.ArrayInitializer(
            *(cg.ArrayInitializer(raw, value) for raw, value in field["value_map"].items())
        )
        args = [entity, field["offset"], field["byte_count"], field["shift"],
                field["bit_count"], field["scale"], field["add"],
                cg.ArrayInitializer(*field["status_commands"]), mappings]
        if profile_index is not None:
            args.append(profile_index)
            args.append(field['_profile_internal'])
        cg.add(var.add_numeric_field(*args))
    for field in config[CONF_BINARY_FIELDS]:
        # Inversion belongs to the field decoder, not ESPHome's entity codegen.
        entity_config = {key: value for key, value in field.items() if key != "inverted"}
        entity = await binary_sensor.new_binary_sensor(entity_config)
        args = [entity, field["offset"], field["byte_count"], field["shift"],
                field["inverted"], cg.ArrayInitializer(*field["status_commands"])]
        if profile_index is not None:
            args.append(profile_index)
            args.append(field['_profile_internal'])
        cg.add(var.add_binary_field(*args))
