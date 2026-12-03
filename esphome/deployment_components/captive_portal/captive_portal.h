#pragma once
#include "esphome/core/defines.h"
#ifdef USE_CAPTIVE_PORTAL
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/components/web_server_base/captive_dns.h"
#include "esphome/components/api/api_server.h"
#include <atomic>

namespace esphome::captive_portal {

class CaptivePortal final : public AsyncWebHandler, public Component {
 public:
  CaptivePortal(web_server_base::WebServerBase *base);
  void setup() override;
  void dump_config() override;
  void loop() override { this->dns_.loop(); }
  float get_setup_priority() const override;
  void start();
  bool is_active() const { return this->active_.load(); }
  void end();
  void set_ota(Component *ota) { this->ota_ = ota; }
  // ESPAsyncWebServer otherwise discards POST bodies before handleRequest().
  bool isRequestHandlerTrivial() const override { return false; }

  bool canHandle(AsyncWebServerRequest *request) const override {
    // Serve captive detection GETs and explicit setup POSTs only while active.
    return this->active_.load() && (request->method() == HTTP_GET || request->method() == HTTP_POST);
  }

  void handle_config(AsyncWebServerRequest *request);

  void handle_action(AsyncWebServerRequest *request, bool factory_reset);

  void handleRequest(AsyncWebServerRequest *req) override;

 protected:
  web_server_base::WebServerBase *base_;
  Component *ota_{nullptr};
  bool initialized_{false};
  std::atomic<bool> active_{false};
  std::atomic<bool> paired_{false};
  std::atomic<uint32_t> window_{0};
  enum class Job : uint8_t { IDLE, SAVING, RESTARTING, ERROR };
  std::atomic<Job> job_{Job::IDLE};
  std::array<uint8_t, 32> key_{};
  ESPPreferenceObject key_pref_;
  std::string boot_nonce_;
  std::string token_(uint32_t window) const;
  bool save_join_pending_(bool pending);
  bool save_key_(const std::array<uint8_t, 32> &key);
  void apply_settings_(uint32_t window, std::string ssid, std::string password,
                       std::array<uint8_t, 32> key, bool new_pairing);
  void factory_reset_(uint32_t window);
  void reply_(AsyncWebServerRequest *request, int status, const char *message);
  web_server_base::CaptiveDNS dns_;
};

extern CaptivePortal *global_captive_portal;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

}  // namespace esphome::captive_portal

#endif
