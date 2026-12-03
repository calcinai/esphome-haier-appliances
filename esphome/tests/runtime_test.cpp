#include "haier_appliance.h"
#include <cassert>
#include <algorithm>
#include <cmath>
#include <deque>
#include <iostream>
#include <string>

namespace esphome {
uint32_t test_now = 0;
std::vector<std::string> test_logs;
void ControllerRegistry::notify_switch_update(switch_::Switch *entity) {
  test_control_updates.push_back({entity, entity->has_state()});
}
void ControllerRegistry::notify_select_update(select::Select *entity) {
  test_control_updates.push_back({entity, entity->has_state()});
}
}
using namespace esphome;
using namespace esphome::haier_appliance;

#include "field_profile_vectors.inc"

struct Bus : uart::UARTComponent {
  std::deque<uint8_t> rx;
  std::vector<std::vector<uint8_t>> tx;
  size_t available() override { return rx.size(); }
  bool read_byte(uint8_t *byte) override {
    if (rx.empty()) return false;
    *byte = rx.front(); rx.pop_front(); return true;
  }
  void write_array(const std::vector<uint8_t> &wire) override { tx.push_back(wire); }
  void inject(const std::vector<uint8_t> &wire) { rx.insert(rx.end(), wire.begin(), wire.end()); }
  void frame(uint8_t command, std::vector<uint8_t> payload = {}, uint8_t flags = 0,
             const std::vector<uint8_t> *key = nullptr, std::array<uint8_t,5> header = {}) {
    std::vector<uint8_t> wire;
    assert(encode_frame(Frame{flags,header,command,payload}, key, wire));
    inject(wire);
  }
  Frame sent(size_t index, const std::vector<uint8_t> *key = nullptr) {
    Frame out; assert(decode_frame(tx.at(index), key, out)); return out;
  }
};

struct Appliance : HaierAppliance {
  bool pending() const { return pending_; }
  uint8_t expected() const { return expected_response_; }
  bool key_valid() const { return key_valid_; }
  const std::vector<uint8_t> &key() const { return key_; }
  bool ready() const { return phase_ == Phase::READY; }
  bool backoff() const { return phase_ == Phase::BACKOFF; }
  bool direct_send(const Frame &frame) { return transmit_(frame); }
  void force_restart() { restart_(test_now,0); }
  static bool extract_for_test(uint16_t offset, uint8_t count, uint8_t shift, uint8_t bits,
                               const std::vector<uint8_t> &payload, uint32_t &raw) {
    return extract_(FieldSpec{offset,count,shift,bits,{}},payload,raw);
  }
};

struct Rig {
  Bus bus, module;
  Appliance appliance;
  binary_sensor::BinarySensor connected;
  text_sensor::TextSensor status, alarm, packet, id, version;
  sensor::Sensor valid, invalid;
  Rig(bool active, bool observer = false) {
    test_now = 0; test_logs.clear();
    appliance.set_uart_parent(&bus);
    appliance.set_mode_active(active);
    if (observer) appliance.set_module_uart(&module);
    appliance.set_poll_interval(1000);
    appliance.set_response_timeout(500);
    appliance.set_connected(&connected);
    appliance.set_raw_status(&status); appliance.set_raw_alarm(&alarm); appliance.set_last_packet(&packet);
    appliance.set_device_id(&id); appliance.set_protocol_version(&version);
    appliance.set_valid_frames(&valid); appliance.set_invalid_frames(&invalid);
    appliance.setup(); appliance.loop();
  }
  void tick(uint32_t elapsed = 0) { test_now += elapsed; appliance.loop(); }
  void capabilities(uint8_t crypto = 0xf1, bool crc = false, size_t size = 38) {
    std::vector<uint8_t> value(size, 0);
    const std::string version = "E++2.17";
    for (size_t i = 0; i < version.size() && i < size; i++) value[i] = version[i];
    if (size > 16) value[16] = crypto;
    if (size > 37) value[37] = crc ? 4 : 0;
    bus.frame(0x62, value); tick();
  }
  void ready_plain(bool crc = false) {
    capabilities(0xf1, crc);
    bus.frame(0x71, {0x12,0x34}, crc ? 0x40 : 0); tick();
    bus.frame(0x02, {0x6d,0x01,0x11}, crc ? 0x40 : 0); tick();
    assert(appliance.ready() && !appliance.pending());
  }
};

void passive_tests() {
  Rig r(false, true);
  assert(r.bus.tx.empty());
  assert(!r.appliance.direct_send(Frame{0,{},0x05,{}}));
  auto key = make_key(0,3);
  r.module.frame(0x61, {0,7});
  r.module.frame(0x64, {1,0,3}, 0x40);
  // Both UARTs have a complete backlog: processing 62 must not clear the observed key.
  std::vector<uint8_t> capability(38,0); capability[37] = 4;
  r.bus.frame(0x62, capability);
  r.bus.frame(0x05, {}, 0xc0, &key);
  r.bus.frame(0x06, {0x6d,0x01,0xff}, 0xc0, &key);
  r.tick();
  assert(r.appliance.key_valid() && r.appliance.key() == key);
  assert(r.status.state == "6D01FF" && r.valid.state == 5 && r.invalid.state == 0);
  assert(r.bus.tx.empty() && r.module.tx.empty() && r.connected.state);
  r.module.frame(0x64, {1,42,0}); r.tick();
  assert(r.appliance.key() == key);
  r.bus.frame(0x04, {1}); r.bus.frame(0xf0); r.tick();
  assert(r.bus.tx.empty());
  r.tick(60000);
  assert(!r.connected.state && r.appliance.key_valid());
  r.bus.frame(0x06, {0x6d,0x01,0x44}, 0xc0, &key); r.tick();
  assert(r.connected.state && r.status.state == "6D0144" && r.invalid.state == 0 && r.bus.tx.empty());

  Rig wrong_direction(false, true);
  wrong_direction.bus.frame(0x64,{1,0,3}); wrong_direction.tick();
  assert(!wrong_direction.appliance.key_valid());
  Rig guarded(true, true);
  assert(guarded.appliance.is_failed() && guarded.bus.tx.empty());
}

void plain_and_report_tests() {
  Rig r(true);
  assert(r.bus.tx.size() == 1 && r.bus.sent(0).command == 0x61 && r.bus.sent(0).flags == 0);
  assert(r.bus.sent(0).payload == std::vector<uint8_t>({0,7}));
  r.capabilities();
  assert(r.version.state == "E++2.17");
  assert(r.bus.sent(1).command == 0x70 && r.bus.sent(1).flags == 0);
  r.bus.frame(0x71,{0x12,0x34}); r.tick();
  assert(r.id.state == "1234");
  assert(r.bus.sent(2).command == 0x01 && r.bus.sent(2).payload == std::vector<uint8_t>({0x4d,1}));
  const std::array<uint8_t,5> header{1,2,3,4,255};
  r.bus.frame(0x06,{0x6d,1,0x22},0x13,nullptr,header); r.tick();
  const auto ack = r.bus.sent(3);
  assert(ack.command == 5 && ack.flags == 0x13 && ack.header == header);
  assert(r.appliance.pending() && r.appliance.expected() == 2);
  r.bus.frame(0x02,{0x6d,2}); r.tick(); assert(r.appliance.pending());
  r.bus.frame(0x03,{},0,nullptr,header); r.tick(); assert(r.appliance.pending());
  r.bus.frame(0x02,{0x6d,1,0x33}); r.tick();
  assert(!r.appliance.pending() && r.status.state == "6D0133");
  size_t count = r.bus.tx.size(); r.tick(999); assert(r.bus.tx.size() == count);
  r.tick(1); assert(r.bus.tx.size() == count+1 && r.bus.sent(count).command == 1);
  r.bus.frame(0x04,{0x44}); r.tick();
  assert(r.alarm.state == "44" && r.appliance.pending());
  // Corrupt reports neither ACK nor advance requests.
  std::vector<uint8_t> corrupt; assert(encode_frame(Frame{0,{},0x06,{0x6d,1,0x55}},nullptr,corrupt));
  corrupt.back() ^= 1; count = r.bus.tx.size(); r.bus.inject(corrupt); r.tick();
  assert(r.bus.tx.size() == count && r.invalid.state == 1 && r.appliance.pending());
  // Unsolicited network queries do not consume a pending status request.
  for (int i=0;i<3;i++) r.bus.frame(0xf0);
  r.tick(); assert(r.bus.tx.size() == count + 3);
  assert(r.bus.sent(count).command == 0xf1 && r.bus.sent(count).payload == std::vector<uint8_t>({0,1,0,0}));
  assert(r.appliance.pending() && r.appliance.expected() == 2);
}

void management_tests() {
  Rig passive(false, true);
  unsigned calls = 0;
  passive.appliance.set_provisioning_handler([&](bool) { ++calls; return true; });
  for (uint8_t command : {0xf2,0xf4,0xf8,0xfd}) {
    passive.bus.frame(command,{0,0}); passive.module.frame(command,{0,0});
  }
  passive.bus.frame(0xf8); passive.tick();
  assert(calls == 0 && passive.bus.tx.empty());

  Rig r(true);
  r.capabilities(); r.bus.frame(0x71,{0x12}); r.tick();
  assert(r.appliance.pending() && r.appliance.expected() == 2);
  std::vector<bool> actions;
  r.appliance.set_provisioning_handler([&](bool start) { actions.push_back(start); return true; });
  const std::array<uint8_t,5> header{255,2,3,4,5};
  for (auto request : {Frame{0x19,header,0xf2,{0,0}}, Frame{0x19,header,0xf4,{0,0}},
                       Frame{0x19,header,0xf8,{}}}) {
    const size_t sent = r.bus.tx.size();
    r.bus.frame(request.command,request.payload,request.flags,nullptr,header); r.tick();
    auto reply = r.bus.sent(sent);
    assert(reply.command == (request.command == 0xf8 ? 5 : request.command+1));
    assert(reply.flags == request.flags && reply.header == header);
    assert(reply.payload == (request.command == 0xf8 ? std::vector<uint8_t>{} : std::vector<uint8_t>{0,0}));
    assert(r.appliance.pending() && r.appliance.expected() == 2);
  }
  assert(actions == std::vector<bool>({true,false,true}));
  for (auto request : {Frame{0,{},0xf2,{}},Frame{0,{},0xf2,{0,2}},Frame{0,{},0xf4,{1,0}},Frame{0,{},0xf8,{0}}}) {
    const size_t sent = r.bus.tx.size();
    r.bus.frame(request.command,request.payload); r.tick();
    assert(r.bus.sent(sent).command == 3 && r.bus.sent(sent).payload == std::vector<uint8_t>({0,0}));
  }
  assert(actions.size() == 3);
  std::vector<uint8_t> corrupt; assert(encode_frame(Frame{0,{},0xf2,{0,0}},nullptr,corrupt));
  corrupt.back() ^= 1; size_t sent = r.bus.tx.size(); r.bus.inject(corrupt); r.tick();
  r.bus.frame(0xf9); r.bus.frame(0xfd,{1,0,1}); r.tick();
  assert(actions.size() == 3 && r.bus.tx.size() == sent);
  r.appliance.set_provisioning_handler([](bool) { return false; });
  r.bus.frame(0xf2,{0,0}); r.tick(); assert(r.bus.sent(sent).command == 3);
  for (auto status : {std::make_pair(uint8_t{1},uint8_t{99}),std::make_pair(uint8_t{2},uint8_t{220}),
                      std::make_pair(uint8_t{3},uint8_t{42}),std::make_pair(uint8_t{0},uint8_t{55})}) {
    r.appliance.set_network_status_provider([status]() { return status; });
    sent = r.bus.tx.size(); r.bus.frame(0xf0,{},0x1f,nullptr,header); r.tick();
    auto reply = r.bus.sent(sent);
    assert(reply.command == 0xf1 && reply.header == header && reply.flags == 0x1f);
    assert(reply.payload == (status.first == 2 ? std::vector<uint8_t>{0,2,0,100} :
                           status.first == 3 ? std::vector<uint8_t>{0,3,0,1} : std::vector<uint8_t>{0,1,0,0}));
  }
  // Capable management polling is specific to exact 2.18, mode one.
  for (int mode : {0,1}) {
    Rig p(true);
    p.appliance.set_poll_interval(60000);
    std::vector<uint8_t> cap(38,0); const std::string ver = "E++2.18";
    std::copy(ver.begin(),ver.end(),cap.begin()); cap[16]=0xf1; cap[27]=mode;
    p.bus.frame(0x62,cap); p.tick(); p.bus.frame(0x71,{0x12}); p.tick();
    p.bus.frame(0x02,{0x6d,1}); p.tick();
    std::vector<bool> transitions;
    p.appliance.set_provisioning_handler([&](bool start) { transitions.push_back(start); return true; });
    p.tick(10000); assert(p.bus.sent(p.bus.tx.size()-1).command == 0xf7);
    p.bus.frame(0x05); p.tick();
    if (mode == 0) { assert(!p.appliance.pending()); continue; }
    assert(p.bus.sent(p.bus.tx.size()-1).command == 0xfc && p.appliance.expected() == 0xfd);
    p.bus.frame(0xfd,{1,0,0},0,nullptr,header); p.tick(); assert(transitions.empty());
    p.bus.frame(0xfd,{1,0}); p.tick(); assert(p.appliance.pending() && transitions.empty());
    p.bus.frame(0xfd,{1,0,0}); p.tick(); assert(transitions == std::vector<bool>({true}));
    // Repeated mode values do not restart provisioning. A clear bit has rising-edge semantics.
    for (const auto &payload : {std::vector<uint8_t>{1,0,0}, {0,0,0}, {0,0,1}, {0,0,1}}) {
      p.tick(10000); assert(p.bus.sent(p.bus.tx.size()-1).command == 0xf7);
      p.bus.frame(0x05); p.tick(); assert(p.appliance.expected() == 0xfd);
      p.bus.frame(0xfd,payload); p.tick();
    }
    assert(transitions == std::vector<bool>({true,false,true}));
    // Repeated clear=1 leaves provisioning open without repeatedly restarting it.
    assert(p.appliance.ready());
  }
  Rig timeout(true); timeout.ready_plain(); timeout.appliance.set_poll_interval(60000);
  timeout.tick(10000); timeout.tick(500); timeout.tick(500); timeout.tick(500);
  assert(timeout.appliance.ready() && !timeout.appliance.pending());
  assert(timeout.bus.sent(timeout.bus.tx.size()-1).command == 0xf7);
  Rig no_handler(true); size_t before = no_handler.bus.tx.size();
  no_handler.bus.frame(0xf2,{0,0}); no_handler.tick();
  assert(no_handler.bus.sent(before).command == 3);
  Rig encrypted(true); encrypted.capabilities(0,true);
  const auto key = encrypted.appliance.key();
  encrypted.bus.frame(0x05,{},0xc0,&key); encrypted.tick();
  encrypted.bus.frame(0x71,{0x12},0xc0,&key); encrypted.tick();
  bool started = false;
  encrypted.appliance.set_provisioning_handler([&](bool value) { started = value; return true; });
  before = encrypted.bus.tx.size();
  encrypted.bus.frame(0xf2,{0,0},0xc7,&key,header); encrypted.tick();
  auto reply = encrypted.bus.sent(before,&key);
  assert(started && reply.command == 0xf3 && reply.flags == 0xc7 && reply.header == header);
  assert(encrypted.appliance.key() == key && encrypted.appliance.expected() == 2);
}

void crypto_tests() {
  for (uint8_t capability : {0,1}) for (bool encrypted_ack : {false,true}) {
    Rig r(true);
    r.capabilities(capability,true,80);
    auto announcement = r.bus.sent(1);
    assert(announcement.command == 0x64 && announcement.flags == 0x40);
    assert(announcement.payload.size() == 3 && announcement.payload[0] == 1);
    const auto key = make_key(announcement.payload[1], announcement.payload[2]);
    assert(r.appliance.key_valid() && r.appliance.key() == key);
    r.bus.frame(0x05,{},encrypted_ack ? 0xc0 : 0x40, &key); r.tick();
    assert(r.bus.sent(2,&key).command == 0x70 && r.bus.sent(2,&key).flags == 0xc0);
    r.bus.frame(0x71,{0x99},0xc0,&key); r.tick();
    assert(r.bus.sent(3,&key).command == 1);
    r.bus.frame(0x02,{0x6d,1,0x99},0xc0,&key); r.tick();
    assert(r.appliance.ready() && !r.appliance.pending() && r.status.state == "6D0199");
    r.tick(60000); assert(!r.connected.state && !r.appliance.key_valid() && r.appliance.backoff());
    r.tick(5000); auto restart = r.bus.sent(r.bus.tx.size()-1);
    assert(restart.command == 0x61 && restart.flags == 0);
  }
  Rig rejected(true); rejected.capabilities(0,true);
  rejected.bus.frame(0x03,{},0x40); rejected.tick();
  assert(!rejected.appliance.key_valid() && rejected.bus.sent(2).command == 0x70 && rejected.bus.sent(2).flags == 0x40);
  Rig timeout(true); timeout.capabilities(1,true);
  timeout.tick(500); timeout.tick(500); timeout.tick(500);
  assert(timeout.bus.tx.size() == 5 && timeout.bus.sent(4).command == 0x70 && !timeout.appliance.key_valid());
}

void timeout_and_format_tests() {
  Rig r(true);
  r.tick(500); r.tick(500); r.tick(500);
  assert(r.bus.tx.size() == 3 && r.appliance.backoff());
  r.tick(4999); assert(r.bus.tx.size() == 3);
  r.tick(1); assert(r.bus.tx.size() == 4);
  Rig short_reply(true); short_reply.capabilities(1,true,7);
  assert(short_reply.appliance.backoff() && !short_reply.appliance.key_valid());
  Rig partial_capability(true); partial_capability.capabilities(0xf1,false,17);
  assert(partial_capability.bus.sent(1).command == 0x70 && partial_capability.bus.sent(1).flags == 0);
  Rig crc(true); crc.ready_plain(true);
  assert(crc.bus.sent(1).flags == 0x40 && crc.bus.sent(2).flags == 0x40);
  Rig passive(false);
  passive.bus.inject({0xff,0xff,8}); passive.tick(); passive.tick(300);
  assert(passive.invalid.state == 1);
  // A slow main loop must drain a queued tail before declaring the frame stale.
  Rig delayed(false);
  std::vector<uint8_t> split;
  assert(encode_frame(Frame{0,{},0x06,{0x6d,1,0x22}},nullptr,split));
  delayed.bus.inject({split.begin(),split.end()-2}); delayed.tick();
  delayed.bus.inject({split.end()-2,split.end()}); delayed.tick(350);
  assert(delayed.valid.state == 1 && delayed.invalid.state == 0);
  assert(delayed.status.state == "6D0122");
  std::vector<uint8_t> large(140,0x11); large[0]=0x6d; large[1]=1;
  passive.bus.frame(0x06,large); passive.tick();
  assert(passive.status.state.size() <= 255 && passive.status.state.find("[truncated]") != std::string::npos);
  assert(passive.packet.state.size() <= 255 && passive.bus.tx.empty());
  passive.bus.frame(0x62,{0x01,0x02,0,0,0,0,0,0}); passive.tick();
  assert(passive.version.state == "hex:0102000000000000");
}

std::vector<uint8_t> profile_payload(uint16_t subcommand = 0x6d01) {
  std::vector<uint8_t> result{static_cast<uint8_t>(subcommand >> 8),static_cast<uint8_t>(subcommand)};
  result.insert(result.end(),PROFILE_DATA.begin(),PROFILE_DATA.end());
  return result;
}

void assert_profile(const std::array<sensor::Sensor,NUMERIC_COUNT> &numeric,
                    const std::array<binary_sensor::BinarySensor,BINARY_COUNT> &binary) {
  for (size_t i=0;i<NUMERIC_COUNT;i++) {
    assert(std::isfinite(numeric[i].state));
    const float tolerance = std::max(0.0001f,std::fabs(EXPECTED_NUMERIC[i])*0.000001f);
    assert(std::fabs(numeric[i].state-EXPECTED_NUMERIC[i]) <= tolerance);
  }
  for (size_t i=0;i<BINARY_COUNT;i++)
    assert(binary[i].has_state() && binary[i].state == EXPECTED_BINARY[i]);
}

void assert_invalid_profile(const std::array<sensor::Sensor,NUMERIC_COUNT> &numeric,
                            const std::array<binary_sensor::BinarySensor,BINARY_COUNT> &binary) {
  for (const auto &field : numeric) assert(std::isnan(field.state));
  for (const auto &field : binary) assert(!field.has_state());
}

void profile_tests() {
  Rig r(false,true);
  std::array<sensor::Sensor,NUMERIC_COUNT> numeric;
  std::array<binary_sensor::BinarySensor,BINARY_COUNT> binary;
  configure_profile(r.appliance,numeric,binary);
  // Explicit YAML selection permits passive decode before an identity response.
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);
  auto inverted = profile_payload(); inverted[3] ^= 0x10;
  r.bus.frame(0x02,inverted); r.tick();
  assert(binary[LIGHT_INDEX].state != EXPECTED_BINARY[LIGHT_INDEX]);
  r.bus.frame(0x02,profile_payload(0x7d01)); r.tick(); assert_profile(numeric,binary);

  // Valid transport carrying another command/subcommand cannot masquerade as these fields.
  r.bus.frame(0x04,{0x6d,0x01,0,0}); r.tick(); assert_profile(numeric,binary);
  r.bus.frame(0x06,{0x6d,0x02,0,0}); r.tick(); assert_profile(numeric,binary);
  r.module.frame(0x06,{0x6d,0x01,0,0}); r.tick(); assert_profile(numeric,binary);
  auto unknown = profile_payload(); unknown[4] = 255;
  r.bus.frame(0x06,unknown); r.tick(); assert(std::isnan(numeric[DRY_CYCLE_INDEX].state));
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);

  // Truncation invalidates only fields missing from a recognized status block.
  auto short_status = profile_payload(); short_status.resize(4);
  r.bus.frame(0x06,short_status); r.tick();
  for (size_t i=0;i<NUMERIC_COUNT;i++)
    assert(MINIMUM_NUMERIC[i] <= 2 ? std::isfinite(numeric[i].state) : std::isnan(numeric[i].state));
  for (size_t i=0;i<BINARY_COUNT;i++) assert(binary[i].has_state() == (MINIMUM_BINARY[i] <= 2));
  r.bus.frame(0x06,{0x6d}); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);

  auto mismatch = PROFILE_ID_BYTES; mismatch[0] ^= 1;
  r.module.frame(0x71,mismatch); r.tick(); assert_profile(numeric,binary);
  r.bus.frame(0x71,mismatch); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  r.module.frame(0x61,{0,7}); r.tick();
  r.appliance.force_restart();
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);
  auto extra = PROFILE_ID_BYTES; extra.push_back(0);
  r.bus.frame(0x71,extra); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.tick();
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);
  r.tick(60000); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);
  assert(r.bus.tx.empty() && r.module.tx.empty());
}

void dynamic_profile_tests() {
  Rig r(false,true);
  std::array<sensor::Sensor,NUMERIC_COUNT> numeric;
  std::array<binary_sensor::BinarySensor,BINARY_COUNT> binary;
  sensor::Sensor second_numeric, unbound;
  binary_sensor::BinarySensor second_binary;
  text_sensor::TextSensor model;
  r.appliance.set_detected_model(&model);
  r.appliance.set_auto_detect_profile(true);
  r.appliance.add_profile(7,PROFILE_TYPE_ID,"Fisher & Paykel DH8060C1");
  r.appliance.add_profile(42,std::string(64,'1'),"Synthetic second profile");
  r.appliance.add_profile(55,"invalid","Invalid profile must never match");
  configure_profile(r.appliance,numeric,binary,7);
  r.appliance.add_numeric_field(&second_numeric,0,1,0,8,10,0,{0x6d01},{},42);
  r.appliance.add_binary_field(&second_binary,1,1,0,false,{0x6d01},42);
  r.appliance.add_numeric_field(&unbound,0,1,0,8,1,0,{0x6d01},{});
  assert(model.state == "Awaiting TypeID");
  r.bus.frame(0x06,profile_payload()); r.tick();
  assert_invalid_profile(numeric,binary);
  assert(std::isnan(second_numeric.state) && std::isnan(unbound.state));
  assert(!r.status.state.empty() && model.state == "Awaiting TypeID");
  // Cached or opposite-direction identity cannot enable a profile.
  r.module.frame(0x71,PROFILE_ID_BYTES); r.tick();
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  std::vector<uint8_t> corrupt; assert(encode_frame(Frame{0,{},0x71,PROFILE_ID_BYTES},nullptr,corrupt));
  corrupt.back() ^= 1; r.bus.inject(corrupt); r.tick();
  assert(model.state == "Awaiting TypeID");
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.tick();
  assert(model.state == "Fisher & Paykel DH8060C1"); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_profile(numeric,binary);
  assert(std::isnan(second_numeric.state) && std::isnan(unbound.state) && !second_binary.has_state());
  const std::vector<uint8_t> other_id(32,0x11), unknown_id(32,0x22);
  r.bus.frame(0x71,other_id); r.tick();
  assert(model.state == "Synthetic second profile"); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,{0x6d,1,7,1}); r.tick();
  assert(second_numeric.state == 70 && second_binary.state && second_binary.has_state());
  assert_invalid_profile(numeric,binary); assert(std::isnan(unbound.state));
  r.bus.frame(0x71,unknown_id); r.tick();
  assert(model.state == "Unknown TypeID" && std::isnan(second_numeric.state) && !second_binary.has_state());
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.bus.frame(0x06,profile_payload()); r.tick();
  assert_profile(numeric,binary);
  auto extra = PROFILE_ID_BYTES; extra.push_back(0);
  r.bus.frame(0x71,extra); r.tick(); assert(model.state == "Invalid TypeID");
  assert_invalid_profile(numeric,binary);
  r.bus.frame(0x71,{}); r.tick(); assert(model.state == "Invalid TypeID");
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.bus.frame(0x06,profile_payload()); r.tick();
  assert_profile(numeric,binary);
  r.appliance.force_restart();
  assert(model.state == "Awaiting TypeID" && r.id.state.empty()); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.bus.frame(0x06,profile_payload()); r.tick();
  assert_profile(numeric,binary);
  r.tick(60000); assert(model.state == "Awaiting TypeID" && r.id.state.empty());
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  r.bus.frame(0x71,PROFILE_ID_BYTES); r.bus.frame(0x06,profile_payload()); r.tick();
  assert_profile(numeric,binary);
  r.module.frame(0x61,{0,7}); r.tick(); assert(model.state == "Awaiting TypeID");
  r.bus.frame(0x06,profile_payload()); r.tick(); assert_invalid_profile(numeric,binary);
  assert(r.bus.tx.empty() && r.module.tx.empty());

  // Active negotiation uses the live70/71 response, then starts ordinary status polling.
  Rig active(true);
  sensor::Sensor value;
  active.appliance.set_auto_detect_profile(true);
  active.appliance.add_profile(0,std::string(64,'1'),"Synthetic active profile");
  active.appliance.add_numeric_field(&value,0,1,0,8,1,0,{0x6d01},{},0);
  active.bus.frame(0x06,{0x6d,1,9}); active.tick(); assert(std::isnan(value.state));
  active.capabilities();
  assert(active.bus.sent(active.bus.tx.size()-1).command == 0x70);
  active.bus.frame(0x71,other_id); active.tick();
  assert(active.bus.sent(active.bus.tx.size()-1).command == 1);
  active.bus.frame(0x02,{0x6d,1,9}); active.tick(); assert(value.state == 9);
  active.appliance.force_restart();
  active.bus.frame(0x06,{0x6d,1,8}); active.tick(); assert(std::isnan(value.state));
  active.capabilities(); active.bus.frame(0x71,unknown_id); active.tick();
  active.bus.frame(0x02,{0x6d,1,8}); active.tick();
  assert(std::isnan(value.state) && active.status.state == "6D0108");
}

void generic_field_edge_tests() {
  Rig r(false);
  sensor::Sensor mapped, scaled, wrong_bits, wrong_offset;
  binary_sensor::BinarySensor inverted, wrong_binary;
  r.appliance.add_numeric_field(&mapped,0,1,0,8,1,0,{0x6d02},{{3,9}});
  r.appliance.add_numeric_field(&scaled,1,2,3,9,0.5f,-2,{0x6d02},{});
  r.appliance.add_numeric_field(&wrong_bits,0,4,31,2,1,0,{0x6d02},{});
  r.appliance.add_numeric_field(&wrong_offset,65535,4,0,32,1,0,{0x6d02},{});
  r.appliance.add_binary_field(&inverted,0,1,0,true,{0x6d02});
  r.appliance.add_binary_field(&wrong_binary,0,1,8,false,{0x6d02});
  r.bus.frame(0x02,{0x6d,2,3,0x12,0x34}); r.tick();
  assert(mapped.state == 9 && scaled.state == 33.0f);
  assert(inverted.has_state() && !inverted.state);
  assert(std::isnan(wrong_bits.state) && std::isnan(wrong_offset.state) && !wrong_binary.has_state());
  r.bus.frame(0x06,{0x6d,2,4,0x12,0x34}); r.tick();
  assert(std::isnan(mapped.state) && inverted.state);
  uint32_t raw = 0;
  assert(Appliance::extract_for_test(0,4,0,32,{0x6d,1,0x89,0xab,0xcd,0xef},raw) && raw == 0x89abcdefu);
  assert(!Appliance::extract_for_test(0,5,0,32,{0x6d,1,0,0,0,0,0},raw));
  assert(!Appliance::extract_for_test(0,4,32,1,{0x6d,1,0,0,0,0},raw));
  assert(!Appliance::extract_for_test(0,1,0,0,{0x6d,1,0},raw));
  r.appliance.set_expected_type_id("invalid");
  r.bus.frame(0x02,{0x6d,2,3,0x12,0x34}); r.tick();
  assert(std::isnan(mapped.state) && !inverted.has_state() && r.bus.tx.empty());
}

void control_tests() {
  Rig r(true);
  HaierSwitch light;
  HaierNumber mode, delay;
  text_sensor::TextSensor result;
  const std::vector<uint8_t> identity(32,0x11);
  r.appliance.set_auto_detect_profile(true);
  r.appliance.add_profile(0,std::string(64,'1'),"Test dryer");
  r.appliance.set_control_status(&result);
  r.appliance.add_control(&light,"Drum light",0,0x5d0d,0,1,1,1,0,{{0,1},{1,0}},1,1,4,1,{0x6d01,0x7d01});
  r.appliance.add_control(&mode,"Mode",0,0x5d02,1,2,1,1,0,{{1,1},{0,2}},1,1,1,1,{0x6d01});
  r.appliance.add_control(&delay,"Delay",0,0x5d04,0,24,0.5,0.5,0,{},0,0,0,0,{});
  assert(!r.appliance.queue_control(0,1));
  assert(r.bus.tx.size()==1);
  r.capabilities(0xf1,true);
  r.bus.frame(0x71,identity,0x40); r.tick();
  // Queued behind the outstanding read. No startup/restore writes.
  const size_t before = r.bus.tx.size();
  assert(r.appliance.queue_control(0,1));r.tick();assert(r.bus.tx.size()==before);
  r.bus.frame(0x02,{0x6d,1,0,0x10},0x40);r.tick();
  assert(!light.state);
  Frame set = r.bus.sent(r.bus.tx.size()-1);
  assert(set.command==1 && set.flags==0x40 && set.payload==std::vector<uint8_t>({0x5d,0x0d,0,0}));
  // Unsolicited reports and wrong subcommands cannot satisfy the write transaction.
  r.bus.frame(0x06,{0x7d,1,0,0},0x40);r.tick();assert(r.appliance.pending() && light.state);
  r.bus.frame(0x02,{0x6d,2,0,0x10},0x40);r.tick();assert(r.appliance.pending() && light.state);
  r.bus.frame(0x02,{0x6d,1,0,0},0x40);r.tick();
  assert(light.state && result.state.find("confirmed by reported value")!=std::string::npos);
  // Drain the readback poll started after the write.
  r.bus.frame(0x02,{0x6d,1,0,0},0x40);r.tick();
  assert(!r.appliance.queue_control(1,0));
  assert(!r.appliance.queue_control(1,NAN));
  assert(!r.appliance.queue_control(2,24.5));
  assert(!r.appliance.queue_control(2,0.25));
  assert(r.appliance.queue_control(1,2));r.tick();
  assert(r.bus.sent(r.bus.tx.size()-1).payload==std::vector<uint8_t>({0x5d,2,0,0}));
  r.bus.frame(0x02,{0x6d,1,0,2},0x40);r.tick();
  assert(mode.state==1 && result.state.find("not confirmed")!=std::string::npos);
  r.bus.frame(0x02,{0x6d,1,0,2},0x40);r.tick();
  assert(r.appliance.queue_control(2,1.5));r.tick();
  assert(r.bus.sent(r.bus.tx.size()-1).payload==std::vector<uint8_t>({0x5d,4,0,3}));
  r.bus.frame(0x02,{0x6d,1,0,2},0x40);r.tick();
  assert(!delay.has_state() && result.state.find("no readback")!=std::string::npos);
  r.bus.frame(0x02,{0x6d,1,0,2},0x40);r.tick();
  assert(r.appliance.queue_control(0,0));r.tick();
  const size_t sent = r.bus.tx.size();
  r.tick(500);assert(r.bus.tx.size()==sent && !r.appliance.pending());
  assert(result.state.find("not retried")!=std::string::npos);
  r.tick();assert(r.bus.sent(r.bus.tx.size()-1).payload==std::vector<uint8_t>({0x4d,1}));
  assert(r.appliance.queue_control(0,0));
  r.bus.frame(0x71,std::vector<uint8_t>(32,0x22),0x40);r.tick();
  assert(!r.appliance.queue_control(0,1) && !light.has_state());
  r.appliance.force_restart();assert(!r.appliance.queue_control(0,1));

  Rig encrypted(true);
  HaierNumber speed;
  encrypted.appliance.set_auto_detect_profile(true);
  encrypted.appliance.add_profile(0,std::string(64,'1'),"Test washer");
  binary_sensor::BinarySensor remote_off;
  remote_off.publish_state(false);
  encrypted.appliance.add_control(&speed,"Spin",0,0x5d19,0,1600,10,10,0,{},0,1,0,8,{0x6d01},false,&remote_off);
  encrypted.capabilities(0,true);
  auto key=encrypted.appliance.key();
  encrypted.bus.frame(0x05,{},0xc0,&key);encrypted.tick();
  encrypted.bus.frame(0x71,identity,0xc0,&key);encrypted.tick();
  encrypted.bus.frame(0x02,{0x6d,1,120},0xc0,&key);encrypted.tick();
  assert(speed.state==1200 && encrypted.appliance.queue_control(0,1400));encrypted.tick();
  auto write=encrypted.bus.sent(encrypted.bus.tx.size()-1,&key);
  assert(write.flags==0xc0 && write.payload==std::vector<uint8_t>({0x5d,0x19,0,140}));
  text_sensor::TextSensor rejection;
  encrypted.appliance.set_control_status(&rejection);
  for (auto reason : {0x0f, 0x10, 0x09}) {
    encrypted.bus.frame(0x03,{0,static_cast<uint8_t>(reason)},0xc0,&key);
    encrypted.tick();
    const char *expected = reason == 0x0f ? "enable Remote mode" :
                           reason == 0x10 ? "door opened" : "rejected by appliance";
    assert(rejection.state.find(expected) != std::string::npos);
    if (reason == 0x09) assert(rejection.state.find("0009") != std::string::npos &&
                               rejection.state.find("Remote mode is off") != std::string::npos);
    encrypted.bus.frame(0x02,{0x6d,1,120},0xc0,&key); encrypted.tick();
    if (reason != 0x09) {
      assert(encrypted.appliance.queue_control(0,1400)); encrypted.tick();
    }
  }
  assert(speed.state==1200 && encrypted.appliance.ready());
  encrypted.appliance.set_mode_active(false);
  assert(!encrypted.appliance.queue_control(0,1000));
  encrypted.appliance.set_mode_active(true);
  test_now+=15000;assert(!encrypted.appliance.queue_control(0,1000));

  Rig queued(true);
  HaierNumber queued_value;
  queued.appliance.set_auto_detect_profile(true);
  queued.appliance.add_profile(0,std::string(64,'1'),"Queued profile");
  queued.appliance.add_control(&queued_value,"Value",0,0x5d03,0,10,1,1,0,{},0,1,0,8,{0x6d01});
  queued.capabilities();queued.bus.frame(0x71,identity);queued.tick();
  for (int i=0;i<8;i++)assert(queued.appliance.queue_control(0,i));
  assert(!queued.appliance.queue_control(0,8));
  test_now+=5000;
  queued.bus.frame(0x02,{0x6d,1,0});queued.tick();
  for (int i=0;i<8;i++)queued.tick();
  for (size_t i=0;i<queued.bus.tx.size();i++) {
    auto frame=queued.bus.sent(i);
    assert(frame.payload.empty() || frame.payload[0]!=0x5d);
  }
}

void running_toggle_tests() {
  for (uint16_t command : {uint16_t{0x5d02}, uint16_t{0x5d21}}) {
    Rig r(true);
    HaierSelect mode;
    HaierSwitch running;
    binary_sensor::BinarySensor remote, cycle;
    text_sensor::TextSensor result;
    r.appliance.set_control_status(&result);
    mode.set_values({1,2});
    const uint8_t offset = command == 0x5d02 ? 1 : 5;
    const uint8_t shift = command == 0x5d02 ? 1 : 7;
    r.appliance.set_auto_detect_profile(true);
    r.appliance.add_profile(0,std::string(64,'1'),"Running toggle test");
    const uint8_t remote_shift = command == 0x5d02 ? 3 : 1;
    r.appliance.add_binary_field(&remote, offset, 1, remote_shift, false, {0x6d01,0x7d01}, 0);
    r.appliance.add_binary_field(&cycle, offset, 1, shift, false, {0x6d01,0x7d01}, 0);
    r.appliance.add_control(&mode,"Run State",0,command,1,2,1,1,0,{{1,1},{0,2}},offset,1,shift,1,{0x6d01,0x7d01},false,&remote,true);
    r.appliance.add_control(&running,"Running",0,command,0,1,1,1,0,{{1,1},{0,0}},offset,1,shift,1,{0x6d01,0x7d01},false,&remote,true,&cycle);
    assert(!r.appliance.has_visible_cycle_control());
    r.appliance.press_start_pause();
    assert(result.state.find("waiting for appliance identification") != std::string::npos);
    running.control(true); assert(r.bus.tx.size()==1); // No identity, no write.
    r.capabilities();r.bus.frame(0x71,std::vector<uint8_t>(32,0x11));r.tick();
    r.appliance.finalize_profile_visibility();
    assert(r.appliance.has_visible_cycle_control());
    r.appliance.press_start_pause();
    assert(result.state.find("waiting for current cycle status") != std::string::npos);
    std::vector<uint8_t> idle(8,0);idle[0]=0x6d;idle[1]=1;
    assert(!r.appliance.queue_control(0,1));
    assert(result.state.find("waiting for Remote mode") != std::string::npos);
    auto enabled = idle;
    enabled[2+offset] |= 1 << remote_shift;
    auto active = enabled;
    active[2+offset] |= 1 << shift;
    r.bus.frame(0x02,idle);r.tick();
    assert(running.has_state() && !running.state && mode.selected==1);
    r.appliance.press_start_pause();
    assert(result.state.find("enable Remote mode") != std::string::npos);
    assert(!r.appliance.queue_control(0,1) && !r.appliance.queue_control(1,1));
    assert(result.state.find("enable Remote mode") != std::string::npos);
    r.bus.frame(0x02,enabled); r.tick();
    // A panel change after enqueueing still wins before the UART write.
    assert(r.appliance.queue_control(1,1));
    const size_t sent_before = r.bus.tx.size();
    r.bus.frame(0x02,idle); r.tick();
    assert(r.bus.tx.size() == sent_before && result.state.find("enable Remote mode") != std::string::npos);
    r.bus.frame(0x02,enabled); r.tick();
    // Management traffic keeps the UART connected even when Remote status ages out.
    test_now += 15001;
    r.bus.frame(0xf0);
    r.tick();
    r.appliance.press_start_pause();
    assert(result.state.find("waiting for current cycle status") != std::string::npos);
    assert(r.appliance.queue_control(1,1));
    size_t stale_start = r.bus.tx.size();
    // Finish any management/status transaction triggered by the elapsed clock.
    if (r.appliance.expected() == 0x05) { r.bus.frame(0x05); r.tick(); }
    r.tick();
    assert(r.bus.sent(r.bus.tx.size()-1).payload == std::vector<uint8_t>({0x4d,1}));
    r.bus.frame(0x02,idle); r.tick();
    assert(result.state.find("enable Remote mode") != std::string::npos);
    for (size_t i = stale_start; i < r.bus.tx.size(); ++i) {
      const auto frame = r.bus.sent(i);
      assert(frame.payload.empty() || frame.payload[0] != 0x5d);
    }
    r.bus.frame(0x02,enabled); r.tick();
    // The panel started the cycle after the button was pressed. Do not reverse direction.
    r.appliance.press_start_pause();
    const auto before_panel_change = r.bus.tx.size();
    r.bus.frame(0x02,active); r.tick();
    assert(r.bus.tx.size()==before_panel_change && result.state.find("cycle status changed") != std::string::npos);
    r.bus.frame(0x02,enabled); r.tick();
    r.appliance.press_start_pause();
    r.appliance.press_start_pause();
    assert(result.state.find("another command is pending") != std::string::npos);
    r.tick();
    assert(!cycle.state);
    assert(!running.state && mode.selected==1 && !cycle.state); // Never optimistic.
    assert(r.bus.sent(r.bus.tx.size()-1).payload==std::vector<uint8_t>({0x5d,static_cast<uint8_t>(command),0,1}));
    r.bus.frame(0x02,active);r.tick();
    assert(running.state && mode.selected==0);
    r.bus.frame(0x02,active);r.tick(); // Drain confirmation poll.
    active[2+offset] &= ~(1 << remote_shift);
    r.bus.frame(0x02,active); r.tick();
    assert(!remote.state && running.state);
    assert(cycle.has_state() && cycle.state);
    r.appliance.press_start_pause();r.tick();
    assert(running.state);
    assert(r.bus.sent(r.bus.tx.size()-1).payload==std::vector<uint8_t>({0x5d,static_cast<uint8_t>(command),0,0}));
    r.bus.frame(0x02,idle);r.tick();
    assert(!running.state && mode.selected==1 && !cycle.state);
    r.appliance.force_restart();assert(!running.has_state() && !mode.has_state() && !cycle.has_state());
  }
}

void select_tests() {
  Rig r(true);
  HaierSelect programme;
  programme.set_values({2, 9});
  r.appliance.set_auto_detect_profile(true);
  r.appliance.add_profile(0,std::string(64,'1'),"Test washer");
  // Standard codes, wire values and option indices are deliberately different.
  r.appliance.add_control(&programme,"Programme",0,0x5d03,2,9,1,1,0,{{5,2},{20,9}},0,1,0,8,{0x6d01,0x7d01});
  programme.make_test_call(1); assert(r.bus.tx.size()==1);
  r.capabilities();r.bus.frame(0x71,std::vector<uint8_t>(32,0x11));r.tick();
  r.bus.frame(0x02,{0x6d,1,5});r.tick();
  assert(programme.has_state() && programme.selected==0);
  r.bus.frame(0x06,{0x7d,1,20});r.tick();
  assert(programme.has_state() && programme.selected==1);
  r.bus.frame(0x06,{0x7d,2,5});r.tick();
  assert(programme.has_state() && programme.selected==1);
  r.bus.frame(0x02,{0x6d,1,5});r.tick();
  assert(programme.has_state() && programme.selected==0);
  const auto before=r.bus.tx.size();
  programme.make_test_call(99);r.tick();assert(r.bus.tx.size()==before);
  programme.make_test_call(1);r.tick();
  assert(programme.selected==0); // No optimistic state change.
  assert(r.bus.sent(r.bus.tx.size()-1).payload==std::vector<uint8_t>({0x5d,3,0,20}));
  r.bus.frame(0x02,{0x6d,1,20});r.tick();assert(programme.selected==1);
  r.bus.frame(0x02,{0x6d,1,99});r.tick();assert(!programme.has_state());
  programme.report(2);programme.report(123);assert(!programme.has_state());
  programme.report(9);r.appliance.force_restart();assert(!programme.has_state());
}

void profile_visibility_tests() {
  for (uint8_t selected : {uint8_t{0},uint8_t{0x11},uint8_t{0x22},uint8_t{0x33}}) {
    Rig r(true);
    sensor::Sensor dryer, washer, intentionally_internal;
    binary_sensor::BinarySensor dryer_flag, washer_flag;
    HaierSwitch dryer_switch, washer_switch, internal_switch;
    HaierNumber dryer_number, washer_number;
    HaierSelect dryer_select, washer_select;
    r.appliance.set_auto_detect_profile(true);
    r.appliance.add_profile(0,std::string(64,'1'),"Dryer");
    r.appliance.add_profile(1,std::string(64,'2'),"Washer");
    intentionally_internal.set_internal(true);
    dryer.set_internal(true);washer.set_internal(true);
    dryer_flag.set_internal(true);washer_flag.set_internal(true);
    dryer_switch.set_internal(true);washer_switch.set_internal(true);internal_switch.set_internal(true);
    dryer_number.set_internal(true);washer_number.set_internal(true);
    dryer_select.set_internal(true);washer_select.set_internal(true);
    r.appliance.add_numeric_field(&dryer,0,1,0,8,1,0,{0x6d01},{},0);
    r.appliance.add_numeric_field(&washer,0,1,0,8,1,0,{0x6d01},{},1);
    r.appliance.add_numeric_field(&intentionally_internal,0,1,0,8,1,0,{0x6d01},{},0,true);
    r.appliance.add_binary_field(&dryer_flag,1,1,0,false,{0x6d01},0);
    r.appliance.add_binary_field(&washer_flag,1,1,0,false,{0x6d01},1);
    r.appliance.add_control(&dryer_switch,"Dryer switch",0,0x5d01,0,1,1,1,0,{},1,1,0,1,{0x6d01});
    r.appliance.add_control(&washer_switch,"Washer switch",1,0x5d01,0,1,1,1,0,{},1,1,0,1,{0x6d01});
    r.appliance.add_control(&dryer_number,"Dryer number",0,0x5d03,0,28,1,1,0,{},0,1,0,8,{0x6d01});
    r.appliance.add_control(&washer_number,"Washer number",1,0x5d03,0,61,1,1,0,{},0,1,0,8,{0x6d01});
    r.appliance.add_control(&dryer_select,"Programme",0,0x5d03,0,28,1,1,0,{},0,1,0,8,{0x6d01});
    r.appliance.add_control(&washer_select,"Programme",1,0x5d03,0,61,1,1,0,{},0,1,0,8,{0x6d01});
    r.appliance.add_control(&internal_switch,"Hidden",0,0x5d04,0,1,1,1,0,{},0,1,0,1,{0x6d01},true);
    r.capabilities();
    if (selected) {r.bus.frame(0x71,std::vector<uint8_t>(32,selected));r.tick();}
    r.appliance.finalize_profile_visibility();
    assert(dryer.is_internal()==(selected!=0x11));
    assert(washer.is_internal()==(selected!=0x22));
    assert(dryer_flag.is_internal()==dryer.is_internal());
    assert(washer_flag.is_internal()==washer.is_internal());
    assert(dryer_switch.is_internal()==dryer.is_internal());
    assert(washer_switch.is_internal()==washer.is_internal());
    assert(dryer_number.is_internal()==dryer.is_internal());
    assert(washer_number.is_internal()==washer.is_internal());
    assert(dryer_select.is_internal()==dryer.is_internal());
    assert(washer_select.is_internal()==washer.is_internal());
    assert(intentionally_internal.is_internal() && internal_switch.is_internal());
    assert(!r.connected.is_internal());
    r.appliance.force_restart();r.appliance.finalize_profile_visibility();
    assert(dryer.is_internal()==(selected!=0x11) && washer.is_internal()==(selected!=0x22));
  }
}

void late_identity_and_queue_tests() {
  const std::vector<uint8_t> type_id(32, 0x11);
  std::vector<uint8_t> hint;
  for (bool second_boot : {false, true}) {
    Rig r(true);
    HaierNumber first, second;
    text_sensor::TextSensor result;
    r.appliance.set_auto_detect_profile(true);
    r.appliance.set_control_status(&result);
    r.appliance.add_profile(0, std::string(64, '1'), "Known appliance");
    r.appliance.add_control(&first,"First",0,0x5d03,0,10,1,1,0,{},0,1,0,8,{0x6d01});
    r.appliance.add_control(&second,"Second",0,0x5d04,0,10,1,1,0,{},0,1,0,8,{0x6d01});
    r.appliance.finalize_profile_visibility(hint);
    assert(first.is_internal() == !second_boot);
    assert(!r.appliance.queue_control(0, 2));
    unsigned rediscoveries = 0;
    r.appliance.set_rediscovery_handler([&](const std::vector<uint8_t> &id) {
      ++rediscoveries;
      hint = id;
    });
    r.capabilities();
    r.bus.frame(0x71, type_id);
    r.tick();
    assert(rediscoveries == (second_boot ? 0 : 1) && hint == type_id);
    r.bus.frame(0x02, {0x6d,1,1});
    r.tick();
    if (!second_boot) continue;
    assert(r.appliance.queue_control(0, 2));
    r.tick();
    assert(r.bus.sent(r.bus.tx.size()-1).payload == std::vector<uint8_t>({0x5d,3,0,2}));
    assert(r.appliance.queue_control(1, 3));
    r.bus.frame(0x03, {0,0x0e});
    r.tick();
    assert(result.state.find("First: rejected") == 0);
    assert(r.bus.sent(r.bus.tx.size()-1).payload == std::vector<uint8_t>({0x4d,1}));
    r.bus.frame(0x02, {0x6d,1,1});
    r.tick();
    assert(r.bus.sent(r.bus.tx.size()-1).payload == std::vector<uint8_t>({0x5d,4,0,3}));
    r.bus.frame(0x02, {0x6d,1,3});
    r.tick();
    assert(result.state == "Second: confirmed by reported value");
  }
}

void control_availability_tests() {
  // Check API notifications as well as local flags; real Switch deduplicates publishes.
  for (bool value : {false, true}) {
    HaierSwitch power;
    test_control_updates.clear();
    power.clear();
    assert(test_control_updates.empty());
    power.report(value);
    assert(power.has_state() && power.state == value);
    assert(test_control_updates.size() == 1 && test_control_updates.back().known);
    power.clear();
    assert(!power.has_state());
    assert(test_control_updates.size() == 2 && !test_control_updates.back().known);
    power.clear();
    assert(test_control_updates.size() == 2);
    power.report(value);
    assert(power.has_state() && power.state == value);
    assert(test_control_updates.size() == 3 && test_control_updates.back().known);
    power.report(value);
    assert(test_control_updates.size() == 3);
  }
  HaierSelect programme;
  programme.set_values({2, 9});
  test_control_updates.clear();
  programme.report(2);
  assert(test_control_updates.size() == 1 && test_control_updates.back().known);
  programme.report(99);
  assert(!programme.has_state());
  assert(test_control_updates.size() == 2 && !test_control_updates.back().known);
  programme.report(99);
  assert(test_control_updates.size() == 2);
  programme.report(2);
  assert(programme.has_state() && programme.selected == 0);
  assert(test_control_updates.size() == 3 && test_control_updates.back().known);
}

int main() {
  passive_tests();
  plain_and_report_tests();
  management_tests();
  crypto_tests();
  timeout_and_format_tests();
  profile_tests();
  dynamic_profile_tests();
  generic_field_edge_tests();
  control_tests();
  select_tests();
  running_toggle_tests();
  assert(washer_remaining_minutes(0) == 0);
  assert(washer_remaining_minutes(0x011e) == 90);
  assert(washer_remaining_minutes(0x003b) == 59 && washer_remaining_minutes(0x0100) == 60);
  assert(washer_remaining_minutes(0x183b) == 1499);
  assert(std::isnan(washer_remaining_minutes(0x013c)) && std::isnan(washer_remaining_minutes(0x1900)));
  assert(std::isnan(washer_remaining_minutes(0xffff)) && std::isnan(washer_remaining_minutes(NAN)));
  profile_visibility_tests();
  late_identity_and_queue_tests();
  control_availability_tests();
  std::cout << "Runtime simulations passed: transport/management state machines, provisioning callbacks, live multi-profile selection, all 50 DH8060C1 fields, bounds/maps/scaling, identity mismatch, stale-state invalidation and passive zero writes\n";
}
