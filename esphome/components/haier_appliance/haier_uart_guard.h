#pragma once
#include "esphome/components/uart/uart.h"
#ifdef USE_LIBRETINY
#include <Arduino.h>
#endif

namespace esphome::haier_appliance {

inline bool read_uart_byte_guarded(uart::UARTComponent *bus, uint8_t *byte) {
  // LibreTiny's ISR and reader both modify RingBufferN::_numElems non-atomically.
  // With one consumer, an available byte cannot disappear before this read.
  if (bus->available() == 0)
    return false;
#ifdef USE_LIBRETINY
  const uint32_t previous_mask = ulPortSetInterruptMask();
  const bool result = bus->read_byte(byte);
  vPortClearInterruptMask(previous_mask);
  return result;
#else
  return bus->read_byte(byte);
#endif
}

}  // namespace esphome::haier_appliance
