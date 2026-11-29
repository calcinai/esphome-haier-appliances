#pragma once
#include <cstddef>
#include "esphome/core/controller_registry.h"
namespace esphome { namespace select {
class Select {
 public:
  virtual ~Select() = default;
  void publish_state(size_t index) {
    selected = index; known = true;
    ControllerRegistry::notify_select_update(this);
  }
  void set_has_state(bool value) { known = value; }
  bool has_state() const { return known; }
  void set_internal(bool value) { internal = value; }
  bool is_internal() const { return internal; }
  void make_test_call(size_t index) { control(index); }
  size_t selected{0}; bool known{false}, internal{false};
 protected:
  virtual void control(size_t index) = 0;
};
}}
