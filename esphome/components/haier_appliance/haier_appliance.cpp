#include "haier_appliance.h"
#include "haier_uart_guard.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/controller_registry.h"
#include "esphome/core/log.h"
#include <algorithm>
#include <cmath>

namespace esphome {
namespace haier_appliance {

static const char *const TAG = "haier_appliance";
static constexpr uint32_t PARTIAL_TIMEOUT_MS = 300;
static constexpr uint32_t SILENCE_TIMEOUT_MS = 60000;
static constexpr uint32_t RESTART_BACKOFF_MS = 5000;
static constexpr uint32_t MANAGEMENT_INTERVAL_MS = 10000;

void HaierAppliance::setup() {
  if (parent_ == nullptr || (mode_active_ && module_uart_ != nullptr)) {
    ESP_LOGE(TAG, "Invalid UART configuration; component disabled");
    mark_failed();
    return;
  }
  restart_(millis(), 0);
  if (valid_frames_ != nullptr)
    valid_frames_->publish_state(0);
  if (invalid_frames_ != nullptr)
    invalid_frames_->publish_state(0);
}

void HaierAppliance::dump_config() {
  ESP_LOGCONFIG(TAG, "Haier appliance transport: %s", mode_active_ ? "active" : "passive");
  ESP_LOGCONFIG(TAG, "Poll interval: %u ms; response timeout: %u ms", static_cast<unsigned>(poll_interval_),
                static_cast<unsigned>(response_timeout_));
  ESP_LOGCONFIG(TAG, "Second module RX observer: %s", module_uart_ != nullptr ? "configured" : "absent");
  ESP_LOGCONFIG(TAG, "Profile fields: %u numeric, %u binary; TypeID guard: %s",
                static_cast<unsigned>(numeric_fields_.size()), static_cast<unsigned>(binary_fields_.size()),
                expected_type_id_configured_ ? "configured" : "absent");
  ESP_LOGCONFIG(TAG, "Live TypeID profile selection: %s; included profiles: %u",
                auto_detect_profile_ ? "required" : "disabled", static_cast<unsigned>(profiles_.size()));
  ESP_LOGCONFIG(TAG, "Appliance network provisioning: %s", provisioning_handler_ ? "configured" : "absent");
}

void HaierAppliance::loop() {
  if (is_failed())
    return;
  const uint32_t now = millis();
  // Module announcements establish the key before pending appliance frames are decoded.
  if (module_uart_ != nullptr)
    read_bus_(module_uart_, module_rx_, true, now);
  read_bus_(parent_, appliance_rx_, false, now);

  if (seen_appliance_ && now - last_appliance_ >= SILENCE_TIMEOUT_MS) {
    if (mode_active_)
      restart_(now, RESTART_BACKOFF_MS);
    else {
      seen_appliance_ = false;
      set_connected_(false);
    }
  }
  if (!mode_active_)
    return;
  if (pending_) {
    if (now - last_sent_ >= response_timeout_) {
      // A lost reply must never replay an appliance action.
      if (!control_pending_ && attempts_ < 3 && transmit_(pending_frame_)) {
        ++attempts_;
        last_sent_ = now;
      } else {
        request_failed_(now);
      }
    }
  } else if (phase_ == Phase::BACKOFF && now - phase_started_ >= backoff_ms_) {
    start_version_(now);
  } else if (phase_ == Phase::READY) {
    if (!control_queue_.empty()) {
      start_control_(now);
    } else if (now - last_network_report_ >= MANAGEMENT_INTERVAL_MS) {
      last_network_report_ = now;
      request_(Frame{transport_flags_(), {}, 0xf7, network_payload_()}, 0x05, now);
    } else if (management_polling_ && now - last_management_poll_ >= MANAGEMENT_INTERVAL_MS) {
      last_management_poll_ = now;
      request_(Frame{transport_flags_(), {}, 0xfc, {}}, 0xfd, now);
    } else if (now - last_poll_ >= poll_interval_) {
      start_poll_(now);
    }
  }
}

void HaierAppliance::read_bus_(uart::UARTComponent *bus, ReceiveChannel &channel, bool module, uint32_t now) {
  const size_t queued = bus->available();
  rx_high_water_ = std::max(rx_high_water_, queued);
  size_t remaining = std::min<size_t>(queued, 1024);
  std::vector<uint8_t> complete;
  while (remaining-- != 0) {
    uint8_t byte;
    if (!read_uart_byte_guarded(bus, &byte))
      break;
    channel.last_byte = now;
    if (channel.stream.feed(byte, complete))
      receive_(complete, module, now);
    else if (channel.stream.error() != nullptr)
      invalid_(channel.stream.error(), &channel.stream.error_prefix(), channel.stream.error_size());
  }
  // Queued bytes may have arrived while another component held up the loop.
  if (channel.stream.has_partial() && now - channel.last_byte >= PARTIAL_TIMEOUT_MS) {
    invalid_("partial timeout", &channel.stream.partial_wire());
    channel.stream.reset();
    ESP_LOGD(TAG, "%s partial frame timed out", module ? "module" : "appliance");
  }
}

void HaierAppliance::receive_(const std::vector<uint8_t> &wire, bool module, uint32_t now) {
  log_wire_(module ? "module_to_appliance" : "appliance_to_module", wire);
  Frame frame;
  const char *error = nullptr;
  if (!decode_frame(wire, key_valid_ ? &key_ : nullptr, frame, &error)) {
    invalid_(error, &wire);
    ESP_LOGD(TAG, "Frame could not be validated (length, checksum, CRC, or missing XOR key)");
    return;
  }
  ++valid_count_;
  if (valid_frames_ != nullptr)
    valid_frames_->publish_state(valid_count_);
  publish_hex_(last_packet_, wire);
  if (module) {
    handle_module_(frame);
    return;
  }
  seen_appliance_ = true;
  last_appliance_ = now;
  set_connected_(true);
  handle_appliance_(frame, now);
}

void HaierAppliance::handle_module_(const Frame &frame) {
  if (mode_active_)
    return;
  if (frame.command == 0x61) {
    crc_enabled_ = false;
    crypto_available_ = false;
    clear_key_();
    set_connected_(false);
  } else if (frame.command == 0x64) {
    if (frame.payload.size() == 3 && frame.payload[0] == 1 && frame.payload[2] >= 1 && frame.payload[2] <= 15) {
      key_ = make_key(frame.payload[1], frame.payload[2]);
      key_valid_ = true;
      crypto_enabled_ = true;
      ESP_LOGD(TAG, "Observed module key announcement (length %u)", frame.payload[2]);
    } else if (frame.payload.size() == 1 && frame.payload[0] == 0) {
      clear_key_();
    }
  }
}

void HaierAppliance::handle_appliance_(const Frame &frame, uint32_t now) {
  if (frame.command == 0x62) {
    const size_t count = std::min<size_t>(frame.payload.size(), 8);
    if (protocol_version_ != nullptr) {
      size_t end = count;
      while (end > 0 && frame.payload[end - 1] == 0)
        --end;
      const bool printable = end > 0 && std::all_of(frame.payload.begin(), frame.payload.begin() + end,
                                                   [](uint8_t byte) { return byte >= 32 && byte <= 126; });
      if (printable)
        protocol_version_->publish_state(std::string(frame.payload.begin(), frame.payload.begin() + end));
      else
        protocol_version_->publish_state(
            "hex:" + hex_(std::vector<uint8_t>(frame.payload.begin(), frame.payload.begin() + count)));
    }
    if (!mode_active_)
      parse_capabilities_(frame);
  } else if (frame.command == 0x71) {
    publish_hex_(device_id_, frame.payload);
    check_identity_(frame.payload);
  }
  if (frame.command == 0x02 || frame.command == 0x06) {
    publish_hex_(raw_status_, frame.payload);
    decode_fields_(frame);
    decode_controls_(frame);
  }
  if (frame.command == 0x04 || frame.command == 0x74)
    publish_hex_(raw_alarm_, frame.payload);

  if (!mode_active_)
    return;
  if (frame.command == 0x04 || frame.command == 0x06) {
    reply_(frame, 0x05);
    // Reports do not satisfy a pending request, including a simultaneous status poll.
    return;
  }
  if (frame.command == 0xf0) {
    reply_(frame, 0xf1, network_payload_());
    return;
  }
  if (frame.command == 0xf2 || frame.command == 0xf4 || frame.command == 0xf8) {
    const bool clear_request = frame.command == 0xf8;
    const bool valid = clear_request ? frame.payload.empty() : frame.payload == std::vector<uint8_t>({0, 0});
    if (valid && provision_(frame.command != 0xf4, now)) {
      reply_(frame, clear_request ? 0x05 : frame.command + 1,
             clear_request ? std::vector<uint8_t>{} : std::vector<uint8_t>{0, 0});
    } else {
      reply_(frame, 0x03, {0, 0});
    }
    return;
  }
  if (!pending_ || frame.header != pending_frame_.header ||
      (frame.flags & 0x3f) != (pending_frame_.flags & 0x3f))
    return;
  if (frame.command == 0x03) {
    ESP_LOGW(TAG, "Appliance rejected pending command %02X", pending_frame_.command);
    request_failed_(now, &frame);
    return;
  }
  if (frame.command != expected_response_)
    return;
  if (pending_frame_.command == 0x01 &&
      (frame.payload.size() < 2 || frame.payload[0] != 0x6d || frame.payload[1] != 0x01))
    return;
  if (pending_frame_.command == 0xfc && frame.payload.size() < 3)
    return;
  pending_ = false;
  if (control_pending_) {
    finish_control_(frame);
    last_poll_ = now - poll_interval_;
    return;
  }
  if (phase_ == Phase::VERSION) {
    if (frame.payload.size() < 8) {
      ESP_LOGW(TAG, "Version response is too short; restarting negotiation");
      restart_(now, RESTART_BACKOFF_MS);
      return;
    }
    parse_capabilities_(frame);
    if (crypto_available_) {
      const uint8_t seed = random_uint32() % 255;
      const uint8_t length = random_uint32() % 15 + 1;
      key_ = make_key(seed, length);
      key_valid_ = true;
      crypto_enabled_ = true;
      phase_ = Phase::KEY;
      Frame request;
      request.flags = crc_enabled_ ? 0x40 : 0;
      request.command = 0x64;
      request.payload = {0x01, seed, length};
      request_(request, 0x05, now);
    } else {
      start_id_(now);
    }
  } else if (phase_ == Phase::KEY) {
    start_id_(now);
  } else if (phase_ == Phase::ID) {
    start_poll_(now);
  } else if (pending_frame_.command == 0xfc) {
    handle_management_(frame, now);
  } else if (pending_frame_.command == 0x01) {
    last_poll_ = now;
  }
}

void HaierAppliance::parse_capabilities_(const Frame &frame) {
  crc_enabled_ = frame.payload.size() > 37 && (frame.payload[37] & 0x04) != 0;
  crypto_available_ = frame.payload.size() > 16 && (frame.payload[16] == 0 || frame.payload[16] == 1);
  static const std::vector<uint8_t> version218{'E', '+', '+', '2', '.', '1', '8', 0};
  management_polling_ = frame.payload.size() > 27 && frame.payload[27] == 1 &&
                        std::equal(version218.begin(), version218.end(), frame.payload.begin());
}

void HaierAppliance::start_version_(uint32_t now) {
  crc_enabled_ = false;
  crypto_available_ = false;
  clear_key_();
  phase_ = Phase::VERSION;
  Frame frame;
  frame.command = 0x61;
  frame.payload = {0x00, 0x07};
  request_(frame, 0x62, now);
}

void HaierAppliance::start_id_(uint32_t now) {
  phase_ = Phase::ID;
  Frame frame;
  frame.flags = transport_flags_();
  frame.command = 0x70;
  request_(frame, 0x71, now);
}

void HaierAppliance::start_poll_(uint32_t now) {
  if (phase_ != Phase::READY) {
    last_network_report_ = now;
    last_management_poll_ = now;
  }
  phase_ = Phase::READY;
  Frame frame;
  frame.flags = transport_flags_();
  frame.command = 0x01;
  frame.payload = {0x4d, 0x01};
  request_(frame, 0x02, now);
}

void HaierAppliance::reply_(const Frame &request, uint8_t command, std::vector<uint8_t> payload) {
  transmit_(Frame{static_cast<uint8_t>((request.flags & 0x3f) | transport_flags_()), request.header,
                  command, std::move(payload)});
}

bool HaierAppliance::provision_(bool start, uint32_t now) {
  // The callback changes network provisioning only; it must preserve API identity and the profile.
  if (!mode_active_ || !provisioning_handler_ || !provisioning_handler_(start)) {
    ESP_LOGW(TAG, "Appliance network provisioning request could not be applied");
    return false;
  }
  appliance_provisioning_ = start;
  last_network_report_ = now - MANAGEMENT_INTERVAL_MS + 100;
  ESP_LOGI(TAG, "Appliance requested network provisioning %s", start ? "start" : "stop");
  return true;
}

std::vector<uint8_t> HaierAppliance::network_payload_() const {
  const auto status = network_status_provider_ ? network_status_provider_() : std::make_pair(uint8_t{1}, uint8_t{0});
  // This local integration never claims a Haier cloud connection (vendor state zero).
  const uint8_t state = status.first >= 1 && status.first <= 3 ? status.first : 1;
  const uint8_t signal = state == 3 ? 1 : state == 2 ? std::min<uint8_t>(status.second, 100) : 0;
  return {0, state, 0, signal};
}

void HaierAppliance::handle_management_(const Frame &frame, uint32_t now) {
  // Only a correlated FD reply to the exact E++2.18/mode-1 FC poll reaches here.
  // Clear-user-info becomes network provisioning only, without erasing local identity.
  if (frame.payload[2] == 1) {
    if (!management_clear_)
      management_clear_ = provision_(true, now);
    return;
  }
  if (frame.payload[2] == 0)
    management_clear_ = false;
  const uint8_t mode = frame.payload[0];
  if (mode == 0 && appliance_provisioning_) {
    if (provision_(false, now))
      management_mode_ = mode;
  } else if (mode == 1 && management_mode_ != mode) {
    if (provision_(true, now))
      management_mode_ = mode;
  } else if (mode == 0) {
    management_mode_ = mode;
  }
}

void HaierAppliance::request_(Frame frame, uint8_t response, uint32_t now) {
  pending_frame_ = frame;
  expected_response_ = response;
  attempts_ = 1;
  last_sent_ = now;
  pending_ = transmit_(frame);
  if (!pending_)
    restart_(now, RESTART_BACKOFF_MS);
}

bool HaierAppliance::transmit_(const Frame &frame) {
  // Every write, including ACKs and retries, passes this runtime guard.
  if (!mode_active_ || parent_ == nullptr || is_failed())
    return false;
  std::vector<uint8_t> wire;
  if (!encode_frame(frame, key_valid_ ? &key_ : nullptr, wire)) {
    ESP_LOGW(TAG, "Could not encode command %02X", frame.command);
    return false;
  }
  log_wire_("esp_to_appliance", wire);
  write_array(wire);
  return true;
}

void HaierAppliance::request_failed_(uint32_t now, const Frame *rejection) {
  pending_ = false;
  if (control_pending_) {
    const auto &c = controls_[active_control_.index];
    std::string reason;
    if (rejection == nullptr) {
      reason = std::string("no reply, not retried") + remote_mode_note_(c);
    } else if (rejection->payload.size() == 2 && rejection->payload[0] == 0 && rejection->payload[1] == 0x0f) {
      reason = "enable Remote mode on the appliance";
    } else if (rejection->payload.size() == 2 && rejection->payload[0] == 0 && rejection->payload[1] == 0x10) {
      reason = "door opened, re-enable Remote mode on the appliance";
    } else {
      reason = "rejected by appliance";
      if (rejection->payload.size() == 2) reason += " (" + hex_(rejection->payload) + ")";
      reason += remote_mode_note_(c);
    }
    control_message_(c.name + ": " + reason);
    control_pending_ = false;
    last_poll_ = now - poll_interval_;
    // Refresh the panel state before dispatching the next queued write.
    if (!control_queue_.empty()) start_poll_(now);
  } else if (phase_ == Phase::KEY) {
    ESP_LOGW(TAG, "Key negotiation failed; continuing without XOR");
    clear_key_();
    start_id_(now);
  } else if (phase_ == Phase::READY && (pending_frame_.command == 0xf7 || pending_frame_.command == 0xfc)) {
    ESP_LOGW(TAG, "Management command %02X was not accepted; status polling continues", pending_frame_.command);
  } else {
    ESP_LOGW(TAG, "Transaction failed after %u attempt(s); restarting after backoff", attempts_);
    restart_(now, RESTART_BACKOFF_MS);
  }
}

void HaierAppliance::restart_(uint32_t now, uint32_t delay) {
  pending_ = false;
  phase_ = Phase::BACKOFF;
  phase_started_ = now;
  backoff_ms_ = delay;
  crc_enabled_ = false;
  crypto_available_ = false;
  management_polling_ = false;
  management_mode_ = 0xff;
  management_clear_ = false;
  clear_key_();
  appliance_rx_.stream.reset();
  module_rx_.stream.reset();
  seen_appliance_ = false;
  clear_identity_();
  set_connected_(false);
}

void HaierAppliance::clear_key_() {
  key_.clear();
  key_valid_ = false;
  crypto_enabled_ = false;
}

uint8_t HaierAppliance::transport_flags_() const {
  return (crc_enabled_ ? 0x40 : 0) | (crypto_enabled_ && key_valid_ ? 0x80 : 0);
}

void HaierAppliance::set_connected_(bool value) {
  if (!connected_initialized_ || connected_value_ != value) {
    connected_initialized_ = true;
    connected_value_ = value;
    if (connected_ != nullptr)
      connected_->publish_state(value);
    if (!value) {
      invalidate_fields_();
      clear_identity_();
    }
  }
}

void HaierAppliance::set_expected_type_id(const std::string &value) {
  expected_type_id_configured_ = true;
  expected_type_id_ = parse_type_id_(value);
  // Legacy explicit selection permits passive decode before a live identity response.
  profile_blocked_ = auto_detect_profile_ || expected_type_id_.size() != 32;
}

std::vector<uint8_t> HaierAppliance::parse_type_id_(const std::string &value) {
  std::vector<uint8_t> bytes;
  if (value.size() != 64)
    return bytes;
  const auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < value.size(); i += 2) {
    const int high = nibble(value[i]), low = nibble(value[i + 1]);
    if (high < 0 || low < 0) {
      return {};
    }
    bytes.push_back(static_cast<uint8_t>((high << 4) | low));
  }
  return bytes;
}

void HaierAppliance::set_auto_detect_profile(bool enabled) {
  auto_detect_profile_ = enabled;
  if (enabled)
    clear_identity_();
}

void HaierAppliance::add_profile(uint16_t index, const std::string &type_id, const std::string &model) {
  if (index != 0xffff)
    profiles_.push_back({index, parse_type_id_(type_id), model});
}

void HaierAppliance::clear_identity_() {
  clear_controls_();
  if (!auto_detect_profile_)
    return;
  selected_profile_ = 0xffff;
  profile_blocked_ = true;
  invalidate_fields_();
  if (detected_model_ != nullptr)
    detected_model_->publish_state("Awaiting TypeID");
  if (device_id_ != nullptr)
    device_id_->publish_state("");
}

void HaierAppliance::add_numeric_field(sensor::Sensor *entity, uint16_t offset, uint8_t byte_count, uint8_t shift,
                                      uint8_t bit_count, float scale, float add,
                                      std::vector<uint16_t> status_commands,
                                      std::vector<std::pair<uint32_t, float>> value_map, uint16_t profile_index, bool internal) {
  numeric_fields_.push_back({entity, {offset, byte_count, shift, bit_count, std::move(status_commands)},
                             scale, add, std::move(value_map), profile_index, internal});
}

void HaierAppliance::add_binary_field(binary_sensor::BinarySensor *entity, uint16_t offset, uint8_t byte_count,
                                     uint8_t shift, bool inverted, std::vector<uint16_t> status_commands,
                                     uint16_t profile_index, bool internal) {
  binary_fields_.push_back({entity, {offset, byte_count, shift, 1, std::move(status_commands)}, inverted, profile_index, internal});
}

void HaierAppliance::check_identity_(const std::vector<uint8_t> &payload) {
  if (auto_detect_profile_) {
    const auto found = std::find_if(profiles_.begin(), profiles_.end(), [&payload](const Profile &profile) {
      return payload.size() == 32 && profile.type_id == payload;
    });
    const uint16_t selected = found == profiles_.end() ? 0xffff : found->index;
    if (selected != selected_profile_ || selected == 0xffff) {
      invalidate_fields_();
      clear_controls_();
    }
    if (visibility_finalized_ && selected != 0xffff && selected != visible_profile_ && rediscovery_handler_)
      rediscovery_handler_(payload);
    selected_profile_ = selected;
    profile_blocked_ = selected == 0xffff;
    if (detected_model_ != nullptr)
      detected_model_->publish_state(found != profiles_.end() ? found->model :
                                     payload.size() == 32 ? "Unknown TypeID" : "Invalid TypeID");
    return;
  }
  if (!expected_type_id_configured_)
    return;
  const bool mismatch = expected_type_id_.size() != 32 || payload != expected_type_id_;
  if (mismatch) {
    if (!profile_blocked_)
      ESP_LOGW(TAG, "Observed TypeID does not match the YAML profile; decoded entities are invalidated");
    invalidate_fields_();
  }
  profile_blocked_ = mismatch;
}

bool HaierAppliance::field_selected_(uint16_t profile_index) const {
  return auto_detect_profile_ ? selected_profile_ != 0xffff && profile_index == selected_profile_
                              : profile_index == 0xffff;
}

bool HaierAppliance::extract_(const FieldSpec &spec, const std::vector<uint8_t> &payload, uint32_t &raw) {
  if (payload.size() < 2 || spec.byte_count < 1 || spec.byte_count > 4 || spec.bit_count < 1 ||
      spec.bit_count > 32 || spec.shift >= 32 || spec.shift + spec.bit_count > spec.byte_count * 8 ||
      spec.offset > payload.size() - 2 || spec.byte_count > payload.size() - 2 - spec.offset)
    return false;
  uint32_t value = 0;
  for (size_t i = 0; i < spec.byte_count; i++)
    value = (value << 8) | payload[2 + spec.offset + i];
  const uint32_t mask = spec.bit_count == 32 ? 0xffffffffu : (1u << spec.bit_count) - 1;
  raw = (value >> spec.shift) & mask;
  return true;
}

void HaierAppliance::decode_fields_(const Frame &frame) {
  if (profile_blocked_ || frame.payload.size() < 2) {
    invalidate_fields_();
    return;
  }
  const uint16_t subcommand = (static_cast<uint16_t>(frame.payload[0]) << 8) | frame.payload[1];
  for (const auto &field : numeric_fields_) {
    if (field.entity == nullptr || !field_selected_(field.profile_index) ||
        std::find(field.spec.status_commands.begin(), field.spec.status_commands.end(), subcommand) ==
            field.spec.status_commands.end())
      continue;
    uint32_t raw;
    if (!extract_(field.spec, frame.payload, raw)) {
      field.entity->publish_state(NAN);
      continue;
    }
    double value = raw;
    if (!field.value_map.empty()) {
      const auto found = std::find_if(field.value_map.begin(), field.value_map.end(),
                                      [raw](const std::pair<uint32_t, float> &entry) { return entry.first == raw; });
      if (found == field.value_map.end()) {
        field.entity->publish_state(NAN);
        continue;
      }
      value = found->second;
    }
    const float scaled = static_cast<float>(value * field.scale + field.add);
    field.entity->publish_state(std::isfinite(scaled) ? scaled : NAN);
  }
  for (auto &field : binary_fields_) {
    if (field.entity == nullptr || !field_selected_(field.profile_index) ||
        std::find(field.spec.status_commands.begin(), field.spec.status_commands.end(), subcommand) ==
            field.spec.status_commands.end())
      continue;
    uint32_t raw;
    if (extract_(field.spec, frame.payload, raw)) {
      field.reported_at = millis();
      field.entity->publish_state((raw != 0) != field.inverted);
    } else {
      field.entity->invalidate_state();
    }
  }
}

void HaierAppliance::invalidate_fields_() {
  for (const auto &field : numeric_fields_)
    if (field.entity != nullptr)
      field.entity->publish_state(NAN);
  for (const auto &field : binary_fields_)
    if (field.entity != nullptr)
      field.entity->invalidate_state();
}

void ControlValue::submit(float value) {
  if (parent_ != nullptr) parent_->queue_control(index_, value);
}

void HaierSwitch::clear() {
  if (!has_state()) return;
  set_has_state(false);
  // An unchanged value must become known again after the appliance reconnects.
  publish_dedup_.next_unknown();
#if defined(USE_SWITCH) && defined(USE_CONTROLLER_REGISTRY)
  ControllerRegistry::notify_switch_update(this);
#endif
}

void HaierSelect::clear() {
  if (!has_state()) return;
  set_has_state(false);
#if defined(USE_SELECT) && defined(USE_CONTROLLER_REGISTRY)
  ControllerRegistry::notify_select_update(this);
#endif
}

void HaierAppliance::finalize_profile_visibility(const std::vector<uint8_t> &discovery_hint) {
  if (!auto_detect_profile_ || visibility_finalized_) return;
  // Called before API setup. Changing EntityBase::internal after setup is unsupported.
  visibility_finalized_ = true;
  visible_profile_ = selected_profile_;
  if (visible_profile_ == 0xffff && discovery_hint.size() == 32) {
    for (const auto &profile : profiles_)
      if (profile.type_id == discovery_hint) visible_profile_ = profile.index;
  }
  for (const auto &f : numeric_fields_)
    if (f.entity != nullptr) f.entity->set_internal(f.internal || f.profile_index != visible_profile_);
  for (const auto &f : binary_fields_)
    if (f.entity != nullptr) f.entity->set_internal(f.internal || f.profile_index != visible_profile_);
  for (const auto &c : controls_) c.entity->hide(c.internal || c.profile != visible_profile_);
  ESP_LOGI(TAG, "Model entity visibility fixed for this boot: profile %u", visible_profile_);
}

void HaierAppliance::add_control(ControlValue *entity, const std::string &name, uint16_t profile,
                                uint16_t command, float minimum, float maximum, float step,
                                float scale, float add, std::vector<std::pair<uint32_t, float>> mapping,
                                uint16_t offset, uint8_t bytes, uint8_t shift, uint8_t bits,
                                std::vector<uint16_t> status_commands, bool internal,
                                binary_sensor::BinarySensor *remote_mode, bool requires_remote_to_start,
                                binary_sensor::BinarySensor *cycle_status) {
  entity->bind(this, controls_.size());
  controls_.push_back({entity, name, profile, command, minimum, maximum, step, scale, add,
                       std::move(mapping), {offset, bytes, shift, bits, std::move(status_commands)}, internal,
                       remote_mode, requires_remote_to_start, cycle_status});
}

bool HaierAppliance::has_visible_cycle_control() const {
  for (const auto &c : controls_)
    if (c.profile == visible_profile_ && c.cycle_status != nullptr) return true;
  return false;
}

void HaierAppliance::press_start_pause() {
  for (size_t index = 0; index < controls_.size(); ++index) {
    const auto &c = controls_[index];
    if (c.profile != selected_profile_ || c.cycle_status == nullptr) continue;
    if (control_pending_ || !control_queue_.empty()) {
      control_message_("Start/Pause: another command is pending");
      return;
    }
    if (!field_fresh_(c.cycle_status, c.profile, millis())) {
      last_poll_ = millis() - poll_interval_;
      control_message_("Start/Pause: waiting for current cycle status, press again");
      return;
    }
    // Fix the intended direction at press time. A later state change cancels it.
    if (queue_control(index, c.cycle_status->state ? 0 : 1))
      control_queue_.back().from_button = true;
    return;
  }
  control_message_("Start/Pause: waiting for appliance identification");
}

void HaierAppliance::control_message_(const std::string &message) {
  ESP_LOGI(TAG, "Control: %s", message.c_str());
  if (control_status_ != nullptr) control_status_->publish_state(message);
}

bool HaierAppliance::queue_control(uint16_t index, float value) {
  if (index >= controls_.size()) return false;
  const auto &c = controls_[index];
  const uint32_t now = millis();
  if (!mode_active_ || is_failed() || !auto_detect_profile_ || profile_blocked_ ||
      selected_profile_ != c.profile || phase_ != Phase::READY || !seen_appliance_ ||
      now - last_appliance_ >= 15000) {
    control_message_(c.name + ": blocked; live matching appliance required");
    return false;
  }
  if (!std::isfinite(value) || value < c.minimum || value > c.maximum || c.step <= 0 ||
      std::fabs((value - c.minimum) / c.step - std::round((value - c.minimum) / c.step)) > 0.001f) {
    control_message_(c.name + ": invalid value");
    return false;
  }
  double raw = c.scale == 0 ? -1 : (value - c.add) / c.scale;
  if (!c.mapping.empty()) {
    const auto found = std::find_if(c.mapping.begin(), c.mapping.end(), [value](const auto &p) {
      return p.second == value;
    });
    if (found == c.mapping.end()) {
      control_message_(c.name + ": unmapped value");
      return false;
    }
    raw = found->first;
  }
  if (!std::isfinite(raw) || raw < 0 || raw > 65535 || std::fabs(raw - std::round(raw)) > 0.001 ||
      (c.command & 0xff00) != 0x5d00 || control_queue_.size() >= 8) {
    control_message_(c.name + ": invalid encoding or queue full");
    return false;
  }
  const auto wire_value = static_cast<uint16_t>(std::lround(raw));
  // A stale on/off report will be refreshed at dispatch. An unknown permission
  // cannot authorise a start; poll now so the caller can try again.
  if (wire_value == 1 && c.requires_remote_to_start &&
      (c.remote_mode == nullptr || !c.remote_mode->has_state() || field_fresh_(c.remote_mode, c.profile, now)) &&
      !remote_start_allowed_(c, wire_value)) {
    last_poll_ = now - poll_interval_;
    return false;
  }
  control_queue_.push_back({index, wire_value, now});
  control_message_(c.name + ": queued");
  return true;
}

const char *HaierAppliance::remote_mode_note_(const ControlSpec &c) {
  return c.remote_mode != nullptr && c.remote_mode->has_state() && !c.remote_mode->state
             ? " (Remote mode is off)" : "";
}

bool HaierAppliance::field_fresh_(const binary_sensor::BinarySensor *entity, uint16_t profile, uint32_t now) const {
  for (const auto &field : binary_fields_)
    if (entity != nullptr && field.entity == entity && field.profile_index == profile)
      return field.entity->has_state() && now - field.reported_at < 15000;
  return false;
}

bool HaierAppliance::remote_start_allowed_(const ControlSpec &c, uint16_t raw) {
  // Both run-control representations use wire value 1 for start/resume and 0 for pause.
  if (raw != 1 || !c.requires_remote_to_start) return true;
  const auto *permission = c.remote_mode;
  const bool known = permission != nullptr && permission->has_state();
  if (known && permission->state) return true;
  control_message_(c.name + (known ? ": enable Remote mode on the appliance"
                                   : ": waiting for Remote mode status"));
  return false;
}

void HaierAppliance::start_control_(uint32_t now) {
  const auto request = control_queue_.front();
  const auto &c = controls_[request.index];
  if (profile_blocked_ || selected_profile_ != c.profile || now - request.queued_at >= 5000 ||
      !seen_appliance_ || now - last_appliance_ >= 15000) {
    control_queue_.erase(control_queue_.begin());
    control_message_(c.name + ": cancelled; stale request or identity");
    return;
  }
  if (request.from_button && (!field_fresh_(c.cycle_status, c.profile, now) ||
                              c.cycle_status->state == (request.raw != 0))) {
    control_queue_.erase(control_queue_.begin());
    control_message_("Start/Pause: cycle status changed or expired, press again");
    return;
  }
  if (request.raw == 1 && c.requires_remote_to_start && c.remote_mode != nullptr && !field_fresh_(c.remote_mode, c.profile, now)) {
    if (!request.polled) {
      control_queue_.front().polled = true;
      start_poll_(now);
      return;
    }
    control_queue_.erase(control_queue_.begin());
    control_message_(c.name + ": cancelled, no fresh Remote mode report");
    return;
  }
  control_queue_.erase(control_queue_.begin());
  if (!remote_start_allowed_(c, request.raw)) return;
  active_control_ = request;
  control_pending_ = true;
  control_message_(c.name + ": sent; awaiting appliance status");
  request_(Frame{transport_flags_(), {}, 0x01,
                 {static_cast<uint8_t>(c.command >> 8), static_cast<uint8_t>(c.command),
                  static_cast<uint8_t>(request.raw >> 8), static_cast<uint8_t>(request.raw)}}, 0x02, now);
}

void HaierAppliance::finish_control_(const Frame &frame) {
  const auto &c = controls_[active_control_.index];
  control_pending_ = false;
  uint32_t raw;
  if (c.feedback.bit_count == 0) {
    // No echoed setpoint exists in the vendor map; do not invent one from remaining time.
    control_message_(c.name + ": status received; setpoint has no readback");
  } else if (extract_(c.feedback, frame.payload, raw) && raw == active_control_.raw) {
    control_message_(c.name + ": confirmed by reported value");
  } else {
    control_message_(c.name + ": not confirmed by reported value" + remote_mode_note_(c));
  }
}

void HaierAppliance::clear_controls_() {
  if (control_pending_) pending_ = false;
  if (control_pending_ || !control_queue_.empty()) control_message_("Cancelled: appliance identity cleared");
  control_pending_ = false;
  control_queue_.clear();
  for (const auto &c : controls_) c.entity->clear();
}

void HaierAppliance::decode_controls_(const Frame &frame) {
  if (profile_blocked_ || frame.payload.size() < 2) return;
  const uint16_t command = (uint16_t(frame.payload[0]) << 8) | frame.payload[1];
  for (const auto &c : controls_) {
    if (!field_selected_(c.profile) || c.feedback.bit_count == 0 ||
        std::find(c.feedback.status_commands.begin(), c.feedback.status_commands.end(), command) ==
          c.feedback.status_commands.end()) continue;
    uint32_t raw;
    if (!extract_(c.feedback, frame.payload, raw)) { c.entity->clear(); continue; }
    float value = raw * c.scale + c.add;
    if (!c.mapping.empty()) {
      const auto found = std::find_if(c.mapping.begin(), c.mapping.end(), [raw](const auto &p) { return p.first == raw; });
      if (found == c.mapping.end()) { c.entity->clear(); continue; }
      value = found->second;
    }
    c.entity->report(value);
  }
}

void HaierAppliance::invalid_(const char *reason, const std::vector<uint8_t> *wire, size_t wire_length) {
  ++invalid_count_;
  if (invalid_frames_ != nullptr)
    invalid_frames_->publish_state(invalid_count_);
  const uint32_t now = millis();
  if (!invalid_logged_ || now - last_invalid_log_ >= 30000) {
    invalid_logged_ = true;
    last_invalid_log_ = now;
    std::vector<uint8_t> prefix;
    if (wire != nullptr)
      prefix.assign(wire->begin(), wire->begin() + std::min<size_t>(wire->size(), 24));
    ESP_LOGW(TAG, "RX invalid: %s; bytes=%u prefix=%s total=%u buffered_peak=%u",
             reason != nullptr ? reason : "validation", static_cast<unsigned>(wire_length != 0 ? wire_length :
               wire != nullptr ? wire->size() : 0), hex_(prefix).c_str(), static_cast<unsigned>(invalid_count_),
             static_cast<unsigned>(rx_high_water_));
  }
}

std::string HaierAppliance::hex_(const std::vector<uint8_t> &bytes) {
  static constexpr char HEX_DIGITS[] = "0123456789ABCDEF";
  std::string result;
  result.reserve(bytes.size() * 2);
  for (uint8_t byte : bytes) {
    result.push_back(HEX_DIGITS[byte >> 4]);
    result.push_back(HEX_DIGITS[byte & 0x0f]);
  }
  return result;
}

void HaierAppliance::publish_hex_(text_sensor::TextSensor *entity, const std::vector<uint8_t> &bytes) {
  if (entity == nullptr)
    return;
  std::string value = hex_(bytes);
  if (value.size() > 255)
    value = value.substr(0, 242) + " [truncated]";
  entity->publish_state(value);
}

void HaierAppliance::log_wire_(const char *direction, const std::vector<uint8_t> &wire) {
  const std::string full = hex_(wire);
  // Split logs to retain the entire packet even with the default logger buffer.
  for (size_t offset = 0; offset < full.size(); offset += 160)
    ESP_LOGD(TAG, "%s hex[%u]: %s", direction, static_cast<unsigned>(offset / 2), full.substr(offset, 160).c_str());
}

}  // namespace haier_appliance
}  // namespace esphome
