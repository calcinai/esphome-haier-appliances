#pragma once
#include "esphome/core/controller_registry.h"
#include "esphome/core/helpers.h"
namespace esphome { namespace switch_ {
class Switch {
 public:
  virtual ~Switch() = default;
  void publish_state(bool value) {
    if (!publish_dedup_.next(value)) return;
    state = value; known = true;
    ControllerRegistry::notify_switch_update(this);
  }
  void set_has_state(bool value) { known = value; }
  bool has_state() const { return known; }
  void set_internal(bool value) { internal=value; }
  bool is_internal() const { return internal; }
  virtual bool assumed_state() { return false; }
  void control(bool value) { write_state(value); }
  bool state{false}, known{false}, internal{false};
 protected:
  Deduplicator<bool> publish_dedup_;
  virtual void write_state(bool value) = 0;
};
}}
