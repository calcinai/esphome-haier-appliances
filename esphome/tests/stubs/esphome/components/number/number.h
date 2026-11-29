#pragma once
namespace esphome { namespace number {
class Number {
 public:
  virtual ~Number() = default;
  void publish_state(float value) { state = value; known = true; }
  void set_has_state(bool value) { known = value; }
  bool has_state() const { return known; }
  void set_internal(bool value) { internal=value; }
  bool is_internal() const { return internal; }
  void make_test_call(float value) { control(value); }
  float state{0}; bool known{false}, internal{false};
 protected:
  virtual void control(float value) = 0;
};
}}
