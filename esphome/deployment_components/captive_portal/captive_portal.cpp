#include "captive_portal.h"
#ifdef USE_CAPTIVE_PORTAL
#include "esphome/core/log.h"
#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/string_ref.h"
#include "esphome/components/wifi/scan_list.h"
#include "esphome/components/wifi/wifi_component.h"
#include "captive_index.h"
#include "commissioning_validation.h"
#include "esphome/components/libretiny/preferences.h"
#include <cstring>

namespace esphome::captive_portal {

ESPHOME_LOG_TAG(TAG, "captive_portal");

void CaptivePortal::handle_config(AsyncWebServerRequest *request) {
  AsyncResponseStream *stream = request->beginResponseStream(ESPHOME_F("application/json"));
  stream->addHeader(ESPHOME_F("Cache-Control"), ESPHOME_F("no-store"));
  char mac_s[MAC_ADDRESS_PRETTY_BUFFER_SIZE];
  const char *mac_str = get_mac_address_pretty_into_buffer(mac_s);
#ifdef USE_ESP8266
  stream->print(ESPHOME_F("{\"mac\":\""));
  stream->print(mac_str);
  stream->print(ESPHOME_F("\",\"name\":\""));
  stream->print(App.get_name().c_str());
  stream->print(ESPHOME_F("\",\"aps\":[{}"));
#else
  stream->printf(R"({"mac":"%s","name":"%s","aps":[{})", mac_str, App.get_name().c_str());
#endif

  // An SSID can contain a " or \ that would break the JSON, so escape it before writing it out. An SSID is at most
  // 32 bytes (IEEE 802.11), so this is large enough that nothing is ever dropped. Reused for every scan result.
  char escaped_ssid[32 * JSON_ESCAPE_MAX_EXPANSION + 1];
  {
    // Invariant: only bounded in-memory work under the lock; the network send
    // happens later in request->send()
    wifi::ScanResultsLock lock(wifi::global_wifi_component);
    const auto &results = wifi::global_wifi_component->get_scan_result();
    for (const auto &scan : results) {
      bool with_auth = false;
      if (!wifi::should_show_scan_entry(results, scan, with_auth))
        continue;

      json_escape_into_buffer(escaped_ssid, scan.get_ssid());
#ifdef USE_ESP8266
      stream->print(ESPHOME_F(",{\"ssid\":\""));
      stream->print(escaped_ssid);
      stream->print(ESPHOME_F("\",\"rssi\":"));
      stream->print(scan.get_rssi());
      stream->print(ESPHOME_F(",\"lock\":"));
      stream->print(with_auth);
      stream->print(ESPHOME_F("}"));
#else
      stream->printf(R"(,{"ssid":"%s","rssi":%d,"lock":%d})", escaped_ssid, scan.get_rssi(), with_auth);
#endif
    }
  }
  const char *job = "idle";
  switch (this->job_.load()) {
    case Job::SAVING: job = "saving"; break;
    case Job::RESTARTING: job = "restarting"; break;
    case Job::ERROR: job = "error"; break;
    default: break;
  }
  stream->printf(R"(],"paired":%s,"token":"%s","job":"%s"})",
                 this->paired_.load() ? "true" : "false", this->token_(this->window_.load()).c_str(), job);
  request->send(stream);
}
// This is ESPHome 2026.11.1's own runtime API-key record. OTA safe mode also
// reads it; keeping one record avoids mismatched API/OTA identities after power loss.
static constexpr uint32_t API_KEY_PREF = 88491486UL;
static constexpr uint32_t WIFI_PREF = 88491487UL;
static constexpr uint32_t WIFI_JOIN_PENDING_PREF = 0x4650574a;

bool CaptivePortal::save_join_pending_(bool pending) {
  auto pref = global_preferences->make_preference<bool>(WIFI_JOIN_PENDING_PREF, true);
  bool verified;
  return pref.save(&pending) && global_preferences->sync() && pref.load(&verified) && verified == pending;
}

std::string CaptivePortal::token_(uint32_t window) const {
  return this->boot_nonce_ + ":" + std::to_string(window);
}

void CaptivePortal::reply_(AsyncWebServerRequest *request, int status, const char *message) {
  auto *response = request->beginResponse(status, ESPHOME_F("text/plain"), message);
  response->addHeader(ESPHOME_F("Cache-Control"), ESPHOME_F("no-store"));
  request->send(response);
}

void CaptivePortal::setup() {
  this->disable_loop();
  uint8_t nonce[16]{};
  random_bytes(nonce, sizeof(nonce));
  char nonce_hex[33];
  this->boot_nonce_ = format_hex_to(nonce_hex, nonce, sizeof(nonce));
  this->key_pref_ = global_preferences->make_preference<api::SavedNoisePsk>(API_KEY_PREF, true);
  api::SavedNoisePsk saved{};
  const bool paired = this->key_pref_.load(&saved) && !noise::NoiseContext::is_all_zeros(saved.psk);
  this->paired_.store(paired);
  if (paired) {
    this->key_ = saved.psk;
    bool pending = false;
    auto pref = global_preferences->make_preference<bool>(WIFI_JOIN_PENDING_PREF, true);
    if (pref.load(&pending) && pending) {
      this->set_interval("confirm_wifi_join", 2000, [this]() {
        if (wifi::global_wifi_component->is_connected() && this->save_join_pending_(false)) {
          this->cancel_interval("confirm_wifi_join");
          this->cancel_timeout("retry_wifi_setup");
        }
      });
      // Offer one bounded retry window on this boot while the submitted network is unconfirmed.
      this->set_timeout("retry_wifi_setup", 60000, [this]() {
        if (!wifi::global_wifi_component->is_connected() && !this->is_active())
          wifi::global_wifi_component->request_ap_provisioning(true);
      });
    }
    // Safe mode constructs OTA and this portal, but no API server.
    if (api::global_api_server != nullptr)
      api::global_api_server->set_noise_psk(this->key_.data());
  } else {
    // Run BEFORE Wi-Fi/API/OTA setup. An unpaired device must never offer an
    // unauthenticated API or uploader, even though upstream compiles that path.
    if (api::global_api_server != nullptr)
      api::global_api_server->mark_failed();
    this->ota_->mark_failed();
    wifi::global_wifi_component->set_boot_ap_provisioning(true);
  }
}

bool CaptivePortal::save_key_(const std::array<uint8_t, 32> &key) {
  api::SavedNoisePsk saved{key}, verified{};
  if (!this->key_pref_.save(&saved) || !global_preferences->sync() ||
      !this->key_pref_.load(&verified) || verified.psk != key)
    return false;
  this->key_ = key;
  this->paired_.store(true);
  return true;
}

void CaptivePortal::apply_settings_(uint32_t window, std::string ssid, std::string password,
                                    std::array<uint8_t, 32> key, bool new_pairing) {
  if (!this->active_.load() || this->window_.load() != window) {
    this->job_.store(Job::IDLE);
    return;
  }
  if (!this->save_join_pending_(true) || (new_pairing && (this->paired_.load() || !this->save_key_(key)))) {
    this->job_.store(Job::ERROR);
    return;
  }
  // Persist without changing the radio yet: the phone gets time to receive
  // success and keep its recovery key before the AP disappears on reboot.
  wifi::SavedWifiSettings saved{}, verified{};
  std::memcpy(saved.ssid, ssid.data(), ssid.size());
  std::memcpy(saved.password, password.data(), password.size());
  auto pref = global_preferences->make_preference<wifi::SavedWifiSettings>(WIFI_PREF, true);
  if (!pref.save(&saved) || !global_preferences->sync() || !pref.load(&verified) ||
      std::memcmp(&saved, &verified, sizeof(saved)) != 0) {
    this->job_.store(Job::ERROR);
    return;
  }
  this->job_.store(Job::RESTARTING);
  this->set_timeout("phone_reboot", 3000, []() { App.safe_reboot(); });
}

void CaptivePortal::factory_reset_(uint32_t window) {
  if (!this->active_.load() || this->window_.load() != window) {
    this->job_.store(Job::IDLE);
    return;
  }
  // Unlike the upstream wrapper, check the actual erase result. FlashDB
  // formats only its configured KVS partition; firmware/eFuse are untouched.
  if (!global_preferences->sync() || fdb_kv_set_default(&global_preferences->db) != FDB_NO_ERR) {
    this->job_.store(Job::ERROR);
    return;
  }
  api::SavedNoisePsk key_check{};
  wifi::SavedWifiSettings wifi_check{};
  auto wifi_pref = global_preferences->make_preference<wifi::SavedWifiSettings>(WIFI_PREF, true);
  if (this->key_pref_.load(&key_check) || wifi_pref.load(&wifi_check)) {
    this->job_.store(Job::ERROR);
    return;
  }
  this->paired_.store(false);
  this->job_.store(Job::RESTARTING);
  if (api::global_api_server != nullptr)
    api::global_api_server->mark_failed();
  this->ota_->mark_failed();
  this->set_timeout("phone_reboot", 3000, []() { App.safe_reboot(); });
}

void CaptivePortal::handle_action(AsyncWebServerRequest *request, bool factory_reset) {
  if (request->method() != HTTP_POST) {
    this->reply_(request, 405, "Use POST.");
    return;
  }
  const uint32_t window = this->window_.load();
  const auto token = request->arg(ESPHOME_F("token"));
  if (token != this->token_(window).c_str()) {
    this->reply_(request, 403, "Setup session expired. Reload this page.");
    return;
  }
  std::string ssid, password;
  std::array<uint8_t, 32> key{};
  const bool new_pairing = !this->paired_.load();
  if (factory_reset) {
    if (request->arg(ESPHOME_F("confirm")) != "RESET") {
      this->reply_(request, 400, "Type RESET to confirm.");
      return;
    }
  } else {
    ssid = request->arg(ESPHOME_F("ssid")).c_str();
    password = request->arg(ESPHOME_F("psk")).c_str();
    // Request-library strings can contain embedded NULs: validate their full lengths.
    const auto ssid_arg = request->arg(ESPHOME_F("ssid"));
    const auto password_arg = request->arg(ESPHOME_F("psk"));
    if (ssid.size() != ssid_arg.length() || password.size() != password_arg.length() ||
        !valid_phone_wifi(ssid, password)) {
      this->reply_(request, 400, "Choose a network and enter a valid Wi-Fi password.");
      return;
    }
    const auto key_arg = request->arg(ESPHOME_F("key"));
    if (new_pairing) {
      std::string hex(key_arg.c_str(), key_arg.length());
      if (!decode_phone_key(hex, key) || request->arg(ESPHOME_F("saved_key")) != "yes") {
        this->reply_(request, 400, "Save the generated Home Assistant key first.");
        return;
      }
    } else if (key_arg.length() != 0) {
      this->reply_(request, 409, "Wi-Fi setup cannot replace an existing pairing key.");
      return;
    }
  }
  Job expected = Job::IDLE;
  if (!this->job_.compare_exchange_strong(expected, Job::SAVING)) {
    if (expected == Job::ERROR) {
      expected = Job::ERROR;
      if (!this->job_.compare_exchange_strong(expected, Job::SAVING)) {
        this->reply_(request, 409, "Another setup action is running.");
        return;
      }
    } else {
      this->reply_(request, 409, "Another setup action is running.");
      return;
    }
  }
  // Only copy bounded values across tasks; never retain the request pointer.
  if (factory_reset) {
    this->defer([this, window]() { this->factory_reset_(window); });
  } else {
    this->defer([this, window, ssid, password, key, new_pairing]() {
      this->apply_settings_(window, ssid, password, key, new_pairing);
    });
  }
  this->reply_(request, 202, "Saving. Keep this page open.");
}

void CaptivePortal::start() {
  // Each start takes a web server reference that end() returns once
  if (this->active_)
    return;
  this->window_.fetch_add(1);
  this->job_.store(Job::IDLE);
  this->base_->init();
  if (!this->initialized_) {
    this->base_->add_handler_without_auth(this);
  }

  this->dns_.start(wifi::global_wifi_component->wifi_soft_ap_ip());

  this->initialized_ = true;
  this->active_.store(true);

  // Enable loop() now that captive portal is active
  this->enable_loop();

  ESP_LOGV(TAG, "Captive portal started");
}

void CaptivePortal::handleRequest(AsyncWebServerRequest *req) {
  if (!this->active_.load()) {
    this->reply_(req, 404, "Setup is closed.");
    return;
  }
  // Captive handlers bypass the upstream middleware, whose default CORS
  // header is '*'. Check Origin explicitly before exposing the session token.
  const auto *origin = req->getHeader("Origin");
  if (origin != nullptr) {
    const auto *host = req->getHeader("Host");
    if (!web_server_base::is_origin_allowed(origin->value().c_str(), origin->value().length(),
                                           host ? host->value().c_str() : nullptr,
                                           host ? host->value().length() : 0, nullptr)) {
      this->reply_(req, 403, "Cross-origin setup requests are not allowed.");
      return;
    }
  }
#ifdef USE_ESP32
  char url_buf[AsyncWebServerRequest::URL_BUF_SIZE];
  StringRef url = req->url_to(url_buf);
#else
  const auto &url = req->url();
#endif
  if (url == ESPHOME_F("/config.json")) {
    this->handle_config(req);
    return;
  } else if (url == ESPHOME_F("/wifisave")) {
    this->handle_action(req, false);
    return;
  } else if (url == ESPHOME_F("/factory-reset")) {
    this->handle_action(req, true);
    return;
  }
  if (req->method() != HTTP_GET) {
    this->reply_(req, 405, "Use GET.");
    return;
  }

  // All other requests get the captive portal page
  // This includes OS captive portal detection endpoints which will trigger
  // the captive portal when they don't receive their expected responses
  auto *response = req->beginResponse(200, ESPHOME_F("text/html"), INDEX_GZ, sizeof(INDEX_GZ));
#ifdef USE_CAPTIVE_PORTAL_GZIP
  response->addHeader(ESPHOME_F("Content-Encoding"), ESPHOME_F("gzip"));
#else
  response->addHeader(ESPHOME_F("Content-Encoding"), ESPHOME_F("br"));
#endif
  response->addHeader(ESPHOME_F("Cache-Control"), ESPHOME_F("no-store"));
  response->addHeader(ESPHOME_F("Referrer-Policy"), ESPHOME_F("no-referrer"));
  req->send(response);
}

void CaptivePortal::end() {
  if (!this->active_.exchange(false))
    return;
  this->window_.fetch_add(1);
  this->disable_loop();
  this->base_->deinit();
  this->dns_.stop();
}

CaptivePortal::CaptivePortal(web_server_base::WebServerBase *base) : base_(base) { global_captive_portal = this; }
float CaptivePortal::get_setup_priority() const {
  // Before WiFi
  return setup_priority::WIFI + 1.0f;
}
void CaptivePortal::dump_config() {
  ESP_LOGCONFIG(TAG, "Phone commissioning: %s; setup window only", this->paired_.load() ? "paired" : "awaiting phone setup");
}

CaptivePortal *global_captive_portal = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

}  // namespace esphome::captive_portal

#endif
