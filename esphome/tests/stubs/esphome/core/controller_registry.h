#pragma once
#include "esphome/core/defines.h"
#include <vector>
namespace esphome {
namespace switch_ { class Switch; }
namespace select { class Select; }
struct TestControlUpdate { const void *entity; bool known; };
inline std::vector<TestControlUpdate> test_control_updates;
class ControllerRegistry {
 public:
  static void notify_switch_update(switch_::Switch *entity);
  static void notify_select_update(select::Select *entity);
};
}
