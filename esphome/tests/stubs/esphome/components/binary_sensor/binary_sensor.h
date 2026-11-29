#pragma once
#include <vector>
namespace esphome { namespace binary_sensor {
class BinarySensor {
 public:
  void publish_state(bool value) { state = value; has_state_ = true; published.push_back(value); }
  void invalidate_state() { has_state_ = false; ++invalidations; }
  bool has_state() const { return has_state_; }
  void set_internal(bool value) { internal=value; }
  bool is_internal() const { return internal; }
  bool internal{false};
  bool state{false};
  bool has_state_{false};
  unsigned invalidations{0};
  std::vector<bool> published;
};
}}
