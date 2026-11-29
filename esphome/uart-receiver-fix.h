#pragma once
#include <ArduinoPrivate.h>
#include "esphome/core/log.h"
inline uint32_t appliance_uart_stsr_before_enable = 0;
inline void enable_appliance_uart_receiver() {
  // LibreTiny 1.14 configures the UART after enabling reception. Restore both
  // the receiver (as Realtek serial_baud does) and its interrupt after begin().
  const uint32_t before = UART0_DEV->DLH_INTCR;
  appliance_uart_stsr_before_enable = UART0_DEV->STSR;
  UART_RxCmd(UART0_DEV, ENABLE);
  // Drain trailing FIFO bytes on idle too, as Realtek serial_irq_set does.
  UART_INTConfig(UART0_DEV, RUART_IER_ERBI | RUART_IER_ETOI, ENABLE);
  ESP_LOGI("uart_receiver", "Restored UART0 RX interrupt: %08lX -> %08lX",
           static_cast<unsigned long>(before), static_cast<unsigned long>(UART0_DEV->DLH_INTCR));
  ESP_LOGI("uart_receiver", "Compiled serial RX ring: %u bytes", unsigned(LT_SERIAL_BUFFER_SIZE));
}
