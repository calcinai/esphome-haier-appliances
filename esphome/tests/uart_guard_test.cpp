#include "haier_uart_guard.h"
#include "haier_codec.h"
#include <cassert>
#include <iostream>
#include <functional>
#include <string>

static uint32_t interrupt_mask = 0;
static std::function<void()> deferred_interrupt;
uint32_t ulPortSetInterruptMask() {
  const auto before = interrupt_mask;
  interrupt_mask = 1;
  return before;
}
void vPortClearInterruptMask(uint32_t mask) {
  interrupt_mask = mask;
  if (mask == 0 && deferred_interrupt) {
    auto callback = std::move(deferred_interrupt);
    deferred_interrupt = nullptr;
    callback();
  }
}

// Models the three count-update instructions in the actual LibreTiny ARM reader.
struct InterruptingBus : esphome::uart::UARTComponent {
  uint8_t bytes[8]{};
  unsigned head{0}, tail{0}, count{0};
  bool inject{true};
  void receive(uint8_t byte) { bytes[head++] = byte; ++count; }
  size_t available() override { return count; }
  bool read_byte(uint8_t *byte) override {
    if (count == 0) return false;
    *byte = bytes[tail++];
    const auto loaded_count = count;
    if (inject) {
      inject = false;
      auto isr = [this]() { receive(0x22); };
      if (interrupt_mask == 0) isr();
      else deferred_interrupt = isr;
    }
    count = loaded_count - 1;
    return true;
  }
  void write_array(const std::vector<uint8_t> &) override { assert(false); }
};

int main() {
  uint8_t byte = 0;
  InterruptingBus broken;
  broken.receive(0x11);
  assert(broken.read_byte(&byte) && byte == 0x11);
  assert(broken.count == 0 && broken.head - broken.tail == 1); // Stranded byte.
  InterruptingBus guarded;
  guarded.receive(0x11);
  assert(esphome::haier_appliance::read_uart_byte_guarded(&guarded,&byte) && byte == 0x11);
  assert(interrupt_mask == 0 && guarded.count == 1);
  assert(esphome::haier_appliance::read_uart_byte_guarded(&guarded,&byte) && byte == 0x22);
  assert(!esphome::haier_appliance::read_uart_byte_guarded(&guarded,&byte));
  InterruptingBus nested;
  nested.receive(0x33); interrupt_mask = 7;
  assert(esphome::haier_appliance::read_uart_byte_guarded(&nested,&byte) && byte == 0x33);
  assert(interrupt_mask == 7 && nested.count == 0);
  vPortClearInterruptMask(0); assert(nested.count == 1);

  using namespace esphome::haier_appliance;
  std::vector<uint8_t> wire, complete;
  Frame decoded;
  const char *error = nullptr;
  assert(encode_frame(Frame{0,{},0x02,{0x6d,1}},nullptr,wire));
  auto bad = wire; bad.back() ^= 1;
  assert(!decode_frame(bad,nullptr,decoded,&error) && std::string(error) == "checksum");
  assert(encode_frame(Frame{0x40,{},0x02,{0x6d,1}},nullptr,bad)); bad.back() ^= 1;
  assert(!decode_frame(bad,nullptr,decoded,&error) && std::string(error) == "CRC");
  const auto key = make_key(1,2);
  assert(encode_frame(Frame{0x80,{},0x02,{0x6d,1}},&key,bad));
  assert(!decode_frame(bad,nullptr,decoded,&error) && std::string(error) == "missing XOR key");
  FrameStream stream;
  for (auto value : {0xff,0xff,9,0,0xff,0xff}) stream.feed(value,complete);
  assert(std::string(stream.error()) == "invalid escape" && stream.error_size() == 6);
  assert(stream.has_partial()); // Retains following sync after corrupt frame.
  for (size_t i=2;i<wire.size();++i) stream.feed(wire[i],complete);
  assert(complete == wire && decode_frame(complete,nullptr,decoded));
  stream.feed(0xff,complete); stream.feed(0xff,complete); stream.feed(3,complete);
  assert(std::string(stream.error()) == "invalid length");
  stream.feed(0xff,complete); stream.feed(0,complete);
  assert(std::string(stream.error()) == "sync noise");
  std::cout << "PASS: deterministic RX count race, guarded read/mask restoration, decode error reasons and resync diagnostics\n";
}
