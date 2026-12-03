#pragma once

#include "haier_codec.h"
#include "esphome/core/component.h"
#include "esphome/components/uart/uart.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/number/number.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/select/select.h"
#include <string>
#include <functional>
#include <utility>
#include <cmath>

namespace esphome {
namespace haier_appliance {

class HaierAppliance;
class ControlValue {
 public:
  virtual ~ControlValue() = default;
  void bind(HaierAppliance *parent, uint16_t index) { parent_ = parent; index_ = index; }
  virtual void report(float value) = 0;
  virtual void clear() = 0;
  virtual void hide(bool hidden) = 0;
 protected:
  void submit(float value);
  HaierAppliance *parent_{nullptr};
  uint16_t index_{0xffff};
};
class HaierNumber : public number::Number, public ControlValue {
 public:
  void report(float value) override { publish_state(value); }
  void clear() override { publish_state(NAN); set_has_state(false); }
  void hide(bool hidden) override { set_internal(hidden); }
 protected:
  void control(float value) override { submit(value); }
};
class HaierSwitch : public switch_::Switch, public ControlValue {
 public:
  void report(float value) override { publish_state(value != 0); }
  void clear() override;
  void hide(bool hidden) override { set_internal(hidden); }
  bool assumed_state() override { return !has_state(); }
 protected:
  void write_state(bool value) override { submit(value ? 1 : 0); }
};
class HaierSelect : public select::Select, public ControlValue {
 public:
  void set_values(std::vector<float> values) { values_ = std::move(values); }
  void report(float value) override {
    for (size_t i = 0; i < values_.size(); ++i) {
      if (values_[i] == value) { publish_state(i); return; }
    }
    clear();
  }
  void clear() override;
  void hide(bool hidden) override { set_internal(hidden); }
 protected:
  void control(size_t index) override {
    if (index < values_.size()) submit(values_[index]);
  }
  std::vector<float> values_;
};

class HaierAppliance : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_mode_active(bool active) { mode_active_ = active; }
  void set_module_uart(uart::UARTComponent *bus) { module_uart_ = bus; }
  void set_poll_interval(uint32_t value) { poll_interval_ = value < 1000 ? 1000 : value; }
  void set_response_timeout(uint32_t value) { response_timeout_ = value < 100 ? 100 : value; }
  void set_raw_status(text_sensor::TextSensor *entity) { raw_status_ = entity; }
  void set_raw_alarm(text_sensor::TextSensor *entity) { raw_alarm_ = entity; }
  void set_last_packet(text_sensor::TextSensor *entity) { last_packet_ = entity; }
  void set_device_id(text_sensor::TextSensor *entity) { device_id_ = entity; }
  void set_protocol_version(text_sensor::TextSensor *entity) { protocol_version_ = entity; }
  void set_detected_model(text_sensor::TextSensor *entity) { detected_model_ = entity; }
  void set_connected(binary_sensor::BinarySensor *entity) { connected_ = entity; }
  void set_valid_frames(sensor::Sensor *entity) { valid_frames_ = entity; }
  void set_invalid_frames(sensor::Sensor *entity) { invalid_frames_ = entity; }
  void set_control_status(text_sensor::TextSensor *entity) { control_status_ = entity; }
  void add_control(ControlValue *entity, const std::string &name, uint16_t profile, uint16_t command,
                   float minimum, float maximum, float step, float scale, float add,
                   std::vector<std::pair<uint32_t, float>> mapping, uint16_t offset, uint8_t bytes,
                   uint8_t shift, uint8_t bits, std::vector<uint16_t> status_commands, bool internal = false,
                   binary_sensor::BinarySensor *remote_mode = nullptr, bool requires_remote_to_start = false,
                   binary_sensor::BinarySensor *cycle_status = nullptr);
  void press_start_pause();
  bool has_visible_cycle_control() const;
  bool queue_control(uint16_t index, float value);
  bool has_selected_profile() const { return auto_detect_profile_ && selected_profile_ != 0xffff; }
  void finalize_profile_visibility(const std::vector<uint8_t> &discovery_hint = {});
  void set_rediscovery_handler(std::function<void(const std::vector<uint8_t> &)> handler) {
    rediscovery_handler_ = std::move(handler);
  }
  void set_provisioning_handler(std::function<bool(bool)> handler) { provisioning_handler_ = std::move(handler); }
  void set_network_status_provider(std::function<std::pair<uint8_t, uint8_t>()> provider) {
    network_status_provider_ = std::move(provider);
  }
  void set_expected_type_id(const std::string &value);
  void set_auto_detect_profile(bool enabled);
  void add_profile(uint16_t index, const std::string &type_id, const std::string &model);
  void add_numeric_field(sensor::Sensor *entity, uint16_t offset, uint8_t byte_count, uint8_t shift,
                         uint8_t bit_count, float scale, float add, std::vector<uint16_t> status_commands,
                         std::vector<std::pair<uint32_t, float>> value_map, uint16_t profile_index = 0xffff,
                         bool internal = false);
  void add_binary_field(binary_sensor::BinarySensor *entity, uint16_t offset, uint8_t byte_count, uint8_t shift,
                        bool inverted, std::vector<uint16_t> status_commands, uint16_t profile_index = 0xffff,
                        bool internal = false);

 protected:
  enum class Phase { BACKOFF, VERSION, KEY, ID, READY };
  struct ReceiveChannel {
    FrameStream stream;
    uint32_t last_byte{0};
  };
  struct FieldSpec {
    uint16_t offset;
    uint8_t byte_count, shift, bit_count;
    std::vector<uint16_t> status_commands;
  };
  struct NumericField {
    sensor::Sensor *entity;
    FieldSpec spec;
    float scale, add;
    std::vector<std::pair<uint32_t, float>> value_map;
    uint16_t profile_index;
    bool internal;
  };
  struct BinaryField {
    binary_sensor::BinarySensor *entity;
    FieldSpec spec;
    bool inverted;
    uint16_t profile_index;
    bool internal;
    uint32_t reported_at{0};
  };
  struct Profile {
    uint16_t index;
    std::vector<uint8_t> type_id;
    std::string model;
  };
  struct ControlSpec {
    ControlValue *entity;
    std::string name;
    uint16_t profile, command;
    float minimum, maximum, step, scale, add;
    std::vector<std::pair<uint32_t, float>> mapping;
    FieldSpec feedback;
    bool internal;
    binary_sensor::BinarySensor *remote_mode;
    bool requires_remote_to_start;
    binary_sensor::BinarySensor *cycle_status;
  };
  struct ControlRequest { uint16_t index, raw; uint32_t queued_at; bool polled{false}, from_button{false}; };
  static const char *remote_mode_note_(const ControlSpec &c);
  bool field_fresh_(const binary_sensor::BinarySensor *entity, uint16_t profile, uint32_t now) const;
  bool remote_start_allowed_(const ControlSpec &c, uint16_t raw);
  void start_control_(uint32_t now);
  void finish_control_(const Frame &frame);
  void control_message_(const std::string &message);
  void clear_controls_();
  void decode_controls_(const Frame &frame);

  void read_bus_(uart::UARTComponent *bus, ReceiveChannel &channel, bool module, uint32_t now);
  void receive_(const std::vector<uint8_t> &wire, bool module, uint32_t now);
  void handle_appliance_(const Frame &frame, uint32_t now);
  void handle_module_(const Frame &frame);
  void parse_capabilities_(const Frame &frame);
  void start_version_(uint32_t now);
  void start_id_(uint32_t now);
  void start_poll_(uint32_t now);
  void reply_(const Frame &request, uint8_t command, std::vector<uint8_t> payload = {});
  bool provision_(bool start, uint32_t now);
  std::vector<uint8_t> network_payload_() const;
  void handle_management_(const Frame &frame, uint32_t now);
  void request_(Frame frame, uint8_t response, uint32_t now);
  bool transmit_(const Frame &frame);
  void request_failed_(uint32_t now, const Frame *rejection = nullptr);
  void restart_(uint32_t now, uint32_t delay);
  void clear_key_();
  uint8_t transport_flags_() const;
  void set_connected_(bool value);
  void invalid_(const char *reason, const std::vector<uint8_t> *wire = nullptr, size_t wire_length = 0);
  void check_identity_(const std::vector<uint8_t> &payload);
  void clear_identity_();
  static std::vector<uint8_t> parse_type_id_(const std::string &value);
  bool field_selected_(uint16_t profile_index) const;
  void decode_fields_(const Frame &frame);
  void invalidate_fields_();
  static bool extract_(const FieldSpec &spec, const std::vector<uint8_t> &payload, uint32_t &raw);
  void publish_hex_(text_sensor::TextSensor *entity, const std::vector<uint8_t> &bytes);
  void log_wire_(const char *direction, const std::vector<uint8_t> &wire);
  static std::string hex_(const std::vector<uint8_t> &bytes);

  bool mode_active_{false};
  uart::UARTComponent *module_uart_{nullptr};
  ReceiveChannel appliance_rx_, module_rx_;
  Phase phase_{Phase::BACKOFF};
  uint32_t poll_interval_{10000}, response_timeout_{500};
  uint32_t phase_started_{0}, backoff_ms_{0}, last_sent_{0}, last_poll_{0}, last_appliance_{0};
  bool seen_appliance_{false}, connected_value_{false}, connected_initialized_{false};
  bool crc_enabled_{false}, crypto_available_{false}, crypto_enabled_{false}, key_valid_{false};
  std::vector<uint8_t> key_;
  bool pending_{false};
  Frame pending_frame_;
  uint8_t expected_response_{0}, attempts_{0};
  uint32_t valid_count_{0}, invalid_count_{0};
  size_t rx_high_water_{0};
  uint32_t last_invalid_log_{0};
  bool invalid_logged_{false};
  std::function<bool(bool)> provisioning_handler_;
  uint16_t visible_profile_{0xffff};
  std::function<void(const std::vector<uint8_t> &)> rediscovery_handler_;
  std::function<std::pair<uint8_t, uint8_t>()> network_status_provider_;
  uint32_t last_network_report_{0}, last_management_poll_{0};
  bool management_polling_{false}, appliance_provisioning_{false}, management_clear_{false};
  uint8_t management_mode_{0xff};
  text_sensor::TextSensor *raw_status_{nullptr}, *raw_alarm_{nullptr}, *last_packet_{nullptr};
  text_sensor::TextSensor *device_id_{nullptr}, *protocol_version_{nullptr}, *detected_model_{nullptr};
  binary_sensor::BinarySensor *connected_{nullptr};
  sensor::Sensor *valid_frames_{nullptr}, *invalid_frames_{nullptr};
  std::vector<NumericField> numeric_fields_;
  std::vector<BinaryField> binary_fields_;
  std::vector<uint8_t> expected_type_id_;
  bool expected_type_id_configured_{false}, profile_blocked_{false};
  std::vector<Profile> profiles_;
  bool auto_detect_profile_{false};
  uint16_t selected_profile_{0xffff};
  std::vector<ControlSpec> controls_;
  std::vector<ControlRequest> control_queue_;
  ControlRequest active_control_{0xffff, 0, 0};
  bool control_pending_{false};
  text_sensor::TextSensor *control_status_{nullptr};
  bool visibility_finalized_{false};
};

}  // namespace haier_appliance
}  // namespace esphome
