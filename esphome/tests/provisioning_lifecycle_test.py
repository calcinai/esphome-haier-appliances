"""Exercise actual local Wi-Fi transition methods with platform I/O mocked.

Run using the pinned ESPHome Python environment. This compiles the production
method bodies and ESPHome's real FixedVector under ASan/UBSan; it is not a radio
or end-to-end captive portal test. No hardware is opened.
"""
from pathlib import Path
import os
import subprocess
import tempfile
import esphome

BASE = Path(__file__).resolve().parents[1]
SOURCE = (BASE / 'deployment_components/wifi/wifi_component.cpp').read_text()
HELPERS = (Path(esphome.__file__).parent / 'core/helpers.h').read_text()


def function(signature):
    start = SOURCE.index(signature)
    brace = SOURCE.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (SOURCE[end] == '{') - (SOURCE[end] == '}')
        end += 1
    return SOURCE[start:end] + '\n'


vector_start = HELPERS.index('template<typename T> class FixedVector {')
vector_end = HELPERS.index('\n};', vector_start) + 3
fixed_vector = HELPERS[vector_start:vector_end]
prefix = r'''
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <map>
#include <new>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#define ESPHOME_ABORT_WITH_REASON(reason) abort()
#define USE_WIFI_AP
#define USE_RTL87XX
#define WIFI_AP_HAS_PORTAL
#define ESP_LOGCONFIG(...)
#define ESP_LOGD(...)
#define ESP_LOGW(...)
#define ESP_LOGI(...)
'''
stub = r'''
struct WiFiAP {
  std::string ssid, password;
  void set_ssid(const char *s) { ssid=s; }
  void set_password(const char *s) { password=s; }
};
struct SavedWifiSettings { char ssid[33], password[65]; };
namespace wifi { using SavedWifiSettings=::SavedWifiSettings; }
struct Preference {
  SavedWifiSettings stored{};
  unsigned writes{0};
  bool load(SavedWifiSettings *s) { *s=stored;return stored.ssid[0]!=0; }
  bool save(SavedWifiSettings *s) { stored=*s; ++writes; return true; }
};
struct Preferences { Preference saved;template<class T>Preference make_preference(uint32_t,bool){return saved;} unsigned syncs{0}; void sync() { ++syncs; } } preferences;
auto *global_preferences=&preferences;
static uint32_t test_clock=0;
uint32_t millis(){return test_clock;}
struct Application { uint32_t get_config_version_hash(){return 1;} uint32_t get_loop_component_start_time() { return 100; } } App;
enum State { WIFI_COMPONENT_STATE_OFF, WIFI_COMPONENT_STATE_DISABLED, SCANNING, AP };
enum class WiFiRetryPhase { INITIAL_CONNECT, OTHER };
struct WiFiComponent {
  FixedVector<WiFiAP> sta_,provisioning_sta_backup_;
  int8_t selected_sta_index_{-1},provisioning_selected_backup_{-1};
  bool boot_ap_provisioning_{false},explicit_ap_provisioning_{false},ap_provisioning_window_armed_{false},connected_{true},ap_setup_{false};
  bool has_ap_{true},closed_{false},fail_ap_{false},portal_{false},scan_running_{false};
  State state_{WIFI_COMPONENT_STATE_OFF};
  WiFiRetryPhase retry_phase_{WiFiRetryPhase::OTHER};
  unsigned num_retried_{5},connect_starts{0},ap_starts{0},delay{0};
  Preference pref_;
  std::map<std::string,std::function<void()>> queued;
  std::map<std::string,unsigned> delays, scheduled;
  bool wifi_scan_in_progress_() const { return scan_running_; }
  bool is_ap_portal_active_() { return portal_; }
  bool has_ap() { return has_ap_; }
  bool has_sta() { return !sta_.empty(); }
  bool is_disabled() { return state_==WIFI_COMPONENT_STATE_DISABLED; }
  bool is_provisioning_closed_() { return closed_; }
  void set_timeout(const char *name,uint32_t ms,std::function<void()> f) {
    delay=ms;delays[name]=ms;++scheduled[name];queued[name]=std::move(f);
  }
  void cancel_timeout(const char *name) { queued.erase(name); }
  void fire(const char *name="haier_ap_provisioning") {
    assert(queued.count(name));test_clock+=delays[name];auto f=std::move(queued[name]);queued.erase(name);f();
  }
  void clear_sta() { sta_.clear();selected_sta_index_=-1; }
  void set_sta(const WiFiAP &ap) { clear_sta();sta_.init(1);sta_.push_back(ap);selected_sta_index_=0; }
  void disable() { state_=WIFI_COMPONENT_STATE_DISABLED;disable_ap_(); }
  void setup_ap_config_() { ++ap_starts;ap_setup_=!fail_ap_;state_=AP; }
  void start_portal_scan_() { state_=SCANNING; }
  void start_ap_portal_() { portal_=ap_setup_;if(portal_)arm_ap_provisioning_window_(); }
  void end_ap_portal_() {
    portal_=false;cancel_timeout("haier_ap_window");ap_provisioning_window_armed_=false;
  }
  void disable_ap_() { ap_setup_=false;end_ap_portal_(); }
  void wifi_mode_(bool,bool) {}
  void wifi_sta_pre_setup_() {}
  void apply_radio_settings_() {}
  void wifi_apply_hostname_() {}
  void transition_to_phase_(WiFiRetryPhase p) {retry_phase_=p;}
  void start();
  void set_last_connected_(uint32_t) {}
  void start_initial_connection_() { ++connect_starts;state_=SCANNING; }
  void arm_ap_provisioning_window_();
  bool request_ap_provisioning(bool start);
  void apply_ap_provisioning_request_(bool start, uint32_t requested_at);
  bool begin_ap_provisioning();
  bool end_ap_provisioning();
  void save_wifi_sta(const char*,const char*);
};
void old_network(WiFiComponent &w) {
  w.sta_={WiFiAP{"first","one"},WiFiAP{"second","two"}};
  w.selected_sta_index_=1;
  std::strcpy(w.pref_.stored.ssid,"old-persisted");
}
'''
methods = ''.join(function(s) for s in (
    'void WiFiComponent::start()',
    'void WiFiComponent::arm_ap_provisioning_window_()',
    'bool WiFiComponent::request_ap_provisioning(bool start)',
    'void WiFiComponent::apply_ap_provisioning_request_(bool start, uint32_t requested_at)',
    'bool WiFiComponent::begin_ap_provisioning()',
    'bool WiFiComponent::end_ap_provisioning()',
    'void WiFiComponent::save_wifi_sta(const char *ssid, const char *password)',
))
tests = r'''
int main() {
  { WiFiComponent w;old_network(w);
    assert(w.request_ap_provisioning(true));assert(w.delay>=50);
    assert(w.has_sta() && w.ap_starts==0);w.fire();
    assert(!w.has_sta() && w.ap_setup_ && w.portal_ && !w.connected_);
    assert(w.provisioning_sta_backup_.size()==2 && w.pref_.writes==0);
    assert(w.begin_ap_provisioning());assert(w.ap_starts==1);
    assert(w.end_ap_provisioning());assert(w.has_sta() && !w.ap_setup_);
    assert(w.sta_.size()==2 && w.sta_[1].password=="two" && w.selected_sta_index_==1);
    assert(w.retry_phase_==WiFiRetryPhase::INITIAL_CONNECT && w.num_retried_==0);
    assert(w.connect_starts==1 && w.pref_.writes==0);
    assert(w.end_ap_provisioning());assert(w.connect_starts==1);
  }
  { WiFiComponent w;old_network(w);w.fail_ap_=true;
    assert(!w.begin_ap_provisioning());assert(w.sta_.size()==2);
    assert(w.selected_sta_index_==1 && !w.explicit_ap_provisioning_ && w.pref_.writes==0);
    assert(w.connect_starts==1);
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());
    w.save_wifi_sta("replacement","new-key");
    assert(!w.explicit_ap_provisioning_ && w.provisioning_sta_backup_.empty());
    assert(w.sta_.size()==1 && w.sta_[0].ssid=="replacement");
    assert(w.pref_.writes==1 && std::string(w.pref_.stored.ssid)=="replacement");
    assert(w.end_ap_provisioning());assert(w.sta_[0].ssid=="replacement");
  }
  { WiFiComponent w;assert(w.begin_ap_provisioning());
    assert(w.end_ap_provisioning());assert(!w.has_sta() && !w.ap_setup_);
    assert(w.state_==WIFI_COMPONENT_STATE_OFF && w.pref_.writes==0);
  }
  { WiFiComponent w;w.ap_setup_=true;w.portal_=true; // First boot ordinary portal.
    assert(w.end_ap_provisioning());assert(!w.ap_setup_ && w.state_==WIFI_COMPONENT_STATE_OFF);
  }
  { WiFiComponent w;old_network(w);
    assert(w.request_ap_provisioning(true));assert(w.request_ap_provisioning(false));
    w.fire();assert(w.ap_starts==0 && w.sta_.size()==2 && w.pref_.writes==0);
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());
    assert(w.request_ap_provisioning(false));assert(w.request_ap_provisioning(true));
    w.fire();assert(w.ap_starts==1 && w.provisioning_sta_backup_.size()==2);
  }
  { WiFiComponent w;w.has_ap_=false;assert(!w.request_ap_provisioning(true));
    w.has_ap_=true;w.state_=WIFI_COMPONENT_STATE_DISABLED;assert(!w.request_ap_provisioning(true));
    w.state_=WIFI_COMPONENT_STATE_OFF;w.closed_=true;assert(!w.request_ap_provisioning(true));
    assert(w.request_ap_provisioning(false));w.fire();
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());
    assert(w.delays["haier_ap_window"]==600000);
    assert(w.begin_ap_provisioning());assert(w.scheduled["haier_ap_window"]==1);
    w.fire("haier_ap_window");w.fire();
    assert(w.sta_.size()==2 && w.sta_[1].ssid=="second" && w.selected_sta_index_==1);
    assert(!w.ap_setup_ && !w.ap_provisioning_window_armed_ && w.pref_.writes==0);
    assert(w.request_ap_provisioning(true));w.fire();assert(w.ap_setup_);
  }
  { WiFiComponent w;w.ap_setup_=true;w.start_ap_portal_(); // Unprovisioned first boot.
    w.fire("haier_ap_window");w.fire();assert(!w.ap_setup_ && !w.has_sta());
    assert(w.state_==WIFI_COMPONENT_STATE_OFF && w.queued.empty());
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());
    w.save_wifi_sta("replacement","new-key");w.fire("haier_ap_window");w.fire();
    assert(!w.ap_setup_ && w.sta_[0].ssid=="replacement" && w.pref_.writes==1);
  }
  { WiFiComponent w;assert(w.begin_ap_provisioning());
    w.save_wifi_sta("replacement","new-key");w.disable_ap_(); // Normal connected teardown.
    assert(!w.queued.count("haier_ap_window") && !w.ap_provisioning_window_armed_);
  }
  { WiFiComponent w;std::strcpy(preferences.saved.stored.ssid,"saved-network");
    w.boot_ap_provisioning_=true;w.start();w.fire();
    assert(w.ap_starts==1 && w.connect_starts==0 && w.portal_);
    assert(w.provisioning_sta_backup_.size()==1 && !w.boot_ap_provisioning_);
    w.fire("haier_ap_window");w.fire();assert(w.sta_[0].ssid=="saved-network" && w.connect_starts==1);
  }
  { WiFiComponent w;w.start();assert(w.connect_starts==1 && w.ap_starts==0); }
  { WiFiComponent w;preferences.saved={};w.boot_ap_provisioning_=true;w.start();w.fire();
    assert(w.ap_starts==1 && w.connect_starts==0 && w.portal_);
  }
  { WiFiComponent w;old_network(w);w.scan_running_=true;
    assert(w.request_ap_provisioning(true));w.fire();
    assert(w.ap_starts==0 && w.sta_.size()==2 && w.queued.count("haier_ap_provisioning"));
    w.scan_running_=false;w.fire();assert(w.ap_starts==1 && w.portal_);
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());w.scan_running_=true;
    assert(w.request_ap_provisioning(false));w.fire();assert(w.ap_setup_ && !w.has_sta() && !w.portal_);
    w.scan_running_=false;w.fire();assert(!w.ap_setup_ && w.sta_.size()==2);
  }
  { WiFiComponent w;old_network(w);w.scan_running_=true;
    assert(w.request_ap_provisioning(true));w.fire();
    assert(w.request_ap_provisioning(false));w.fire();
    w.scan_running_=false;w.fire();assert(w.ap_starts==0 && w.sta_.size()==2);
  }
  { WiFiComponent w;old_network(w);w.scan_running_=true;
    assert(w.request_ap_provisioning(true));
    unsigned retries=0;
    while(w.queued.count("haier_ap_provisioning") && retries++<200)w.fire();
    assert(retries<200 && w.queued.empty() && w.ap_starts==0 && w.sta_.size()==2 && w.pref_.writes==0);
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());w.scan_running_=true;
    w.fire("haier_ap_window");assert(!w.portal_ && w.ap_setup_);
    for(unsigned i=0;i<120;i++)w.fire();
    assert(!w.portal_ && w.ap_setup_ && w.queued.count("haier_ap_provisioning"));
    assert(w.delays["haier_ap_provisioning"]==1000 && w.pref_.writes==0);
    w.scan_running_=false;w.fire();assert(!w.ap_setup_ && w.sta_.size()==2);
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());w.scan_running_=true;
    assert(w.request_ap_provisioning(false));w.fire();assert(!w.portal_ && w.ap_setup_);
    assert(w.request_ap_provisioning(true));w.fire();assert(!w.portal_);
    w.scan_running_=false;w.fire();assert(w.portal_ && w.ap_setup_ && w.ap_starts==1);
  }
  { WiFiComponent w;old_network(w);assert(w.begin_ap_provisioning());w.scan_running_=true;
    assert(w.request_ap_provisioning(false));w.fire();
    assert(w.request_ap_provisioning(true));
    for(unsigned i=0;i<120;i++)w.fire();
    assert(!w.portal_ && w.ap_setup_ && w.queued.count("haier_ap_provisioning"));
    w.scan_running_=false;w.fire();assert(!w.ap_setup_ && w.sta_.size()==2);
  }
  std::cout << "PASS: 22 Wi-Fi provisioning lifecycle scenarios (real transition methods + FixedVector; mocked radio/preferences)\n";
}
'''
with tempfile.TemporaryDirectory(prefix='haier-wifi-tests-') as d:
    source=Path(d)/'test.cpp'
    source.write_text(prefix+fixed_vector+stub+methods+tests)
    binary=Path(d)/'test'
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra','-Werror',
                    '-fsanitize=address,undefined','-g',str(source),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
