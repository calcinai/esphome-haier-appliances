#pragma once
#include <string>
#include <vector>
namespace esphome { namespace text_sensor {
class TextSensor {
 public:
  void publish_state(const std::string &value) { state = value; published.push_back(value); }
  std::string state;
  std::vector<std::string> published;
};
}}
