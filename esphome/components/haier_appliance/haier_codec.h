#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace esphome {
namespace haier_appliance {

// WH1260F1 reports a separate hour and minute byte in the same status frame.
inline float washer_remaining_minutes(float packed) {
  if (!std::isfinite(packed) || packed < 0 || packed > 0xffff) return NAN;
  const auto raw = static_cast<uint16_t>(packed);
  const unsigned hours = raw >> 8;
  const unsigned minutes = raw & 0xff;
  return hours <= 24 && minutes < 60 ? static_cast<float>(hours * 60 + minutes) : NAN;
}

struct Frame {
  uint8_t flags{0};
  std::array<uint8_t, 5> header{};
  uint8_t command{0};
  std::vector<uint8_t> payload;
};

inline std::vector<uint8_t> make_key(uint8_t seed, uint8_t len) {
  // Original firmware table at 0x08161830; seed selects a wrapping window.
  static constexpr uint8_t TABLE[256] = {
      0xb4, 0x1c, 0x84, 0x71, 0xd9, 0x11, 0xcc, 0x6f, 0x3a, 0x38, 0xf5, 0xc4, 0x8a, 0xb2, 0x3f, 0xb7,
      0xd9, 0x18, 0x13, 0xb3, 0x0b, 0x36, 0xf8, 0xd3, 0x0b, 0x30, 0xdb, 0x3d, 0x19, 0x0b, 0xf9, 0xc4,
      0x8b, 0xd1, 0xa5, 0xe5, 0x11, 0xe5, 0xc4, 0x58, 0x6b, 0x88, 0x1e, 0xad, 0x5e, 0xfe, 0xcf, 0x35,
      0xc1, 0xdd, 0x2f, 0x0c, 0x07, 0xc9, 0x23, 0x10, 0x25, 0xe9, 0xc2, 0x3a, 0xd7, 0xa2, 0x89, 0xa2,
      0xe1, 0x72, 0xf1, 0x26, 0xc6, 0xbf, 0xf4, 0x45, 0xbf, 0xf1, 0x9b, 0xa6, 0x6f, 0x7e, 0xd7, 0xcc,
      0xc6, 0xca, 0x5d, 0x07, 0xdd, 0x9e, 0xe9, 0x89, 0x4d, 0xf9, 0x01, 0x5f, 0x01, 0xdf, 0x94, 0x92,
      0x1d, 0x4e, 0xf6, 0x35, 0x6f, 0x31, 0x0c, 0x0a, 0x53, 0xcc, 0x44, 0xb2, 0x2c, 0x4c, 0xa2, 0x5a,
      0x7f, 0xa9, 0x6c, 0xa1, 0x7b, 0x8e, 0xca, 0xf4, 0xc8, 0x7c, 0x19, 0x99, 0xc9, 0x38, 0xbf, 0x92,
      0xd4, 0xce, 0xc1, 0x14, 0x66, 0xd9, 0xfa, 0xe6, 0x0e, 0x29, 0xb1, 0x62, 0x64, 0x40, 0xfa, 0x8d,
      0xf8, 0xf8, 0xaf, 0x7f, 0x90, 0x96, 0x56, 0xa4, 0x2a, 0xa5, 0x1b, 0xc4, 0x4a, 0x36, 0x43, 0x44,
      0xe0, 0x33, 0x31, 0xe4, 0x38, 0x22, 0x37, 0xa9, 0xf6, 0x33, 0xeb, 0xcd, 0x62, 0x89, 0x27, 0x10,
      0x45, 0xc4, 0xf7, 0x06, 0x7c, 0xc1, 0x8f, 0x79, 0xf6, 0x91, 0x18, 0xd8, 0xc5, 0xf4, 0xb4, 0x70,
      0x17, 0xf0, 0x6d, 0xa5, 0x6a, 0xc4, 0x4d, 0x58, 0x79, 0x0e, 0x46, 0xbd, 0x5e, 0xac, 0x31, 0xf6,
      0xe5, 0xd5, 0xae, 0x0b, 0x5e, 0x09, 0x96, 0x8d, 0x0c, 0xad, 0xa5, 0xa7, 0xb7, 0xdd, 0xa0, 0xc2,
      0x5c, 0x85, 0x32, 0x3f, 0xdc, 0xbf, 0xc5, 0xca, 0x1b, 0xaf, 0x67, 0x6b, 0x12, 0xe9, 0x49, 0x7f,
      0xa6, 0x7b, 0x7c, 0xfc, 0xb3, 0x12, 0x20, 0xf8, 0x5b, 0x6a, 0x37, 0x0d, 0x4e, 0xa9, 0x91, 0x8d,
  };
  if (len > 15)
    return {};
  std::vector<uint8_t> key;
  key.reserve(len);
  for (uint8_t i = 0; i < len; i++)
    key.push_back(TABLE[static_cast<uint8_t>(seed + i)]);
  return key;
}

inline uint16_t crc16_arc(const uint8_t *data, size_t length) {
  uint16_t crc = 0;
  for (size_t i = 0; i < length; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++)
      crc = static_cast<uint16_t>((crc >> 1) ^ ((crc & 1) ? 0xa001 : 0));
  }
  return crc;
}

inline void append_stuffed(std::vector<uint8_t> &wire, uint8_t byte) {
  wire.push_back(byte);
  if (byte == 0xff)
    wire.push_back(0x55);
}

// Flags already contain CRC(40)/XOR(80). An explicit empty key models the reset key.
inline bool encode_frame(const Frame &frame, const std::vector<uint8_t> *key, std::vector<uint8_t> &wire) {
  wire.clear();
  const bool encrypted = (frame.flags & 0x80) != 0;
  if (frame.payload.size() > 246 || (encrypted && key == nullptr))
    return false;
  std::vector<uint8_t> body{static_cast<uint8_t>(frame.payload.size() + 8), frame.flags};
  body.insert(body.end(), frame.header.begin(), frame.header.end());
  body.push_back(frame.command);
  body.insert(body.end(), frame.payload.begin(), frame.payload.end());
  uint8_t checksum = 0;
  wire = {0xff, 0xff};
  for (size_t i = 0; i < body.size(); i++) {
    checksum = static_cast<uint8_t>(checksum + body[i]);
    // Plaintext checksums include inserted 55 bytes; XOR checksums do not.
    if (!encrypted && body[i] == 0xff)
      checksum = static_cast<uint8_t>(checksum + 0x55);
    uint8_t byte = body[i];
    if (encrypted && i >= 7 && !key->empty())
      byte ^= (*key)[(i - 7) % key->size()];
    append_stuffed(wire, byte);
  }
  append_stuffed(wire, checksum);
  if (frame.flags & 0x40) {
    const uint16_t crc = crc16_arc(body.data(), body.size());
    append_stuffed(wire, static_cast<uint8_t>(crc >> 8));
    append_stuffed(wire, static_cast<uint8_t>(crc));
  }
  // The original encoder's byte counter wraps above 255.
  if (wire.size() > 255) {
    wire.clear();
    return false;
  }
  return true;
}

inline bool decode_frame(const std::vector<uint8_t> &wire, const std::vector<uint8_t> *key, Frame &out,
                         const char **error = nullptr) {
  const auto reject = [error](const char *reason) { if (error != nullptr) *error = reason; return false; };
  if (error != nullptr) *error = nullptr;
  if (wire.size() < 11 || wire.size() > 516 || wire[0] != 0xff || wire[1] != 0xff)
    return reject("frame size/sync");
  std::vector<uint8_t> body;
  body.reserve(wire.size() - 2);
  for (size_t i = 2; i < wire.size(); i++) {
    const uint8_t byte = wire[i];
    body.push_back(byte);
    if (byte == 0xff && (++i == wire.size() || wire[i] != 0x55))
      return reject("escape");
  }
  if (body.size() < 9 || body[0] < 8 || body[0] == 255)
    return reject("length");
  const size_t length = body[0];
  const uint8_t flags = body[1];
  const bool encrypted = (flags & 0x80) != 0;
  if (body.size() != length + 1 + ((flags & 0x40) ? 2 : 0))
    return reject("length");
  if (encrypted && key == nullptr)
    return reject("missing XOR key");
  if (encrypted && !key->empty()) {
    for (size_t i = 7; i < length; i++)
      body[i] ^= (*key)[(i - 7) % key->size()];
  }
  uint8_t checksum = 0;
  for (size_t i = 0; i < length; i++) {
    checksum = static_cast<uint8_t>(checksum + body[i]);
    if (!encrypted && body[i] == 0xff)
      checksum = static_cast<uint8_t>(checksum + 0x55);
  }
  if (checksum != body[length])
    return reject("checksum");
  if (flags & 0x40) {
    const uint16_t expected = static_cast<uint16_t>((body[length + 1] << 8) | body[length + 2]);
    if (crc16_arc(body.data(), length) != expected)
      return reject("CRC");
  }
  out.flags = flags;
  for (size_t i = 0; i < out.header.size(); i++)
    out.header[i] = body[i + 2];
  out.command = body[7];
  out.payload.assign(body.begin() + 8, body.begin() + length);
  return true;
}

class FrameStream {
 public:
  bool has_partial() const { return !buffer_.empty(); }
  const std::vector<uint8_t> &partial_wire() const { return buffer_; }
  const char *error() const { return error_; }
  const std::vector<uint8_t> &error_prefix() const { return error_prefix_; }
  size_t error_size() const { return error_size_; }

  void reset() {
    buffer_.clear();
    count_ = 0;
    needed_ = 0;
    length_ = 0;
    escaped_ = false;
  }

  // Emits one complete wire frame. decode_frame() must validate its checksum/CRC.
  bool feed(uint8_t byte, std::vector<uint8_t> &complete) {
    complete.clear();
    error_ = nullptr;
    if (buffer_.size() < 2) {
      if (byte == 0xff)
        buffer_.push_back(byte);
      else if (!buffer_.empty()) {
        buffer_.push_back(byte);
        reject_("sync noise");
      }
      return false;
    }
    if (count_ == 0) {
      // Repeated FF bytes retain the latest two sync bytes; FF is not a valid length.
      if (byte == 0xff)
        return false;
      if (byte < 8) {
        buffer_.push_back(byte);
        reject_("invalid length");
        return false;
      }
      length_ = byte;
    } else if (escaped_) {
      if (byte != 0x55) {
        buffer_.push_back(byte);
        reject_("invalid escape");
        if (byte == 0xff)
          buffer_ = {0xff, 0xff};
        return false;
      }
      buffer_.push_back(byte);
      byte = 0xff;
      escaped_ = false;
      return accept_(byte, complete);
    } else if (byte == 0xff) {
      buffer_.push_back(byte);
      escaped_ = true;
      return false;
    }
    buffer_.push_back(byte);
    return accept_(byte, complete);
  }

 protected:
  bool accept_(uint8_t byte, std::vector<uint8_t> &complete) {
    ++count_;
    if (count_ == 2)
      needed_ = length_ + 1 + ((byte & 0x40) ? 2 : 0);
    if (count_ == needed_) {
      complete.swap(buffer_);
      reset();
      return true;
    }
    if (buffer_.size() >= 516)
      reject_("oversize");
    return false;
  }

  void reject_(const char *reason) {
    error_ = reason;
    error_size_ = buffer_.size();
    const size_t count = buffer_.size() < 24 ? buffer_.size() : 24;
    error_prefix_.assign(buffer_.begin(), buffer_.begin() + count);
    reset();
  }

  std::vector<uint8_t> buffer_;
  size_t count_{0};
  size_t needed_{0};
  uint8_t length_{0};
  bool escaped_{false};
  const char *error_{nullptr};
  std::vector<uint8_t> error_prefix_;
  size_t error_size_{0};
};

}  // namespace haier_appliance
}  // namespace esphome
