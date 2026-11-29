#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace esphome { namespace uart {
class UARTComponent {
 public:
  virtual ~UARTComponent() = default;
  virtual size_t available() = 0;
  virtual bool read_byte(uint8_t *) = 0;
  virtual void write_array(const std::vector<uint8_t> &) = 0;
};
class UARTDevice {
 public:
  void set_uart_parent(UARTComponent *parent) { parent_ = parent; }
  void write_array(const std::vector<uint8_t> &bytes) { parent_->write_array(bytes); }
  void check_uart_settings(uint32_t) {}
 protected:
  UARTComponent *parent_{nullptr};
};
}}
