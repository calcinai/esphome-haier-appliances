#pragma once
#include <cstdint>
namespace esphome {
inline uint32_t random_uint32() { return 42; }
// Match ESPHome's switch deduplication, including an explicit unknown value.
template<typename T> class Deduplicator {
 public:
  bool next(T value) {
    if (has_value_ && !value_unknown_ && last_value_ == value) return false;
    has_value_ = true;
    value_unknown_ = false;
    last_value_ = value;
    return true;
  }
  bool next_unknown() {
    const bool changed = !value_unknown_;
    value_unknown_ = true;
    return changed;
  }
 protected:
  bool has_value_{false}, value_unknown_{false};
  T last_value_{};
};
}
