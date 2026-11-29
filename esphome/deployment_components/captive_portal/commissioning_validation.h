#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace esphome::captive_portal {

// The phone sends hex; its recovery display uses ESPHome's base64 representation.
inline bool decode_phone_key(const std::string &hex, std::array<uint8_t, 32> &key) {
  if (hex.size() != 64)
    return false;
  uint8_t nonzero = 0;
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < key.size(); i++) {
    int a = nibble(hex[2 * i]), b = nibble(hex[2 * i + 1]);
    if (a < 0 || b < 0)
      return false;
    key[i] = (a << 4) | b;
    nonzero |= key[i];
  }
  return nonzero != 0;
}

inline bool valid_phone_wifi(const std::string &ssid, const std::string &password) {
  if (ssid.empty() || ssid.size() > 32 || ssid.find('\0') != std::string::npos ||
      password.find('\0') != std::string::npos)
    return false;
  if (password.empty() || (password.size() >= 8 && password.size() <= 63))
    return true;
  if (password.size() != 64)
    return false;
  for (char c : password)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
      return false;
  return true;
}

}  // namespace esphome::captive_portal
