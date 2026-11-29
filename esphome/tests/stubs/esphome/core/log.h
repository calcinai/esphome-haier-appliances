#pragma once
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
namespace esphome {
extern std::vector<std::string> test_logs;
inline void test_log(const char *, const char *fmt, ...) {
  char buffer[2048];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  test_logs.emplace_back(buffer);
}
}
#define ESP_LOGE(...) esphome::test_log(__VA_ARGS__)
#define ESP_LOGW(...) esphome::test_log(__VA_ARGS__)
#define ESP_LOGI(...) esphome::test_log(__VA_ARGS__)
#define ESP_LOGD(...) esphome::test_log(__VA_ARGS__)
#define ESP_LOGCONFIG(...) esphome::test_log(__VA_ARGS__)
