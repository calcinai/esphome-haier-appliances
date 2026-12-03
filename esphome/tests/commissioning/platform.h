#pragma once
#include <array>
#include <atomic>
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#define USE_CAPTIVE_PORTAL
#define USE_CAPTIVE_PORTAL_GZIP
#define PROGMEM
#define ESPHOME_F(x) x
#define ESPHOME_LOG_TAG(...)
#define ESP_LOGCONFIG(...)
#define ESP_LOGV(...)
#define MAC_ADDRESS_PRETTY_BUFFER_SIZE 18
#define JSON_ESCAPE_MAX_EXPANSION 6
static constexpr int HTTP_GET=1, HTTP_POST=2;
struct AsyncWebServerResponse {
  int status{200}; std::string body; std::map<std::string,std::string> headers;
  virtual ~AsyncWebServerResponse()=default;
  void addHeader(const char *name,const char *value){headers[name]=value;}
};
struct AsyncResponseStream:AsyncWebServerResponse {
  void print(const char *s){body+=s;}
  void print(int n){body+=std::to_string(n);}
  void printf(const char *format,...){char buf[2048];va_list args;va_start(args,format);vsnprintf(buf,sizeof(buf),format,args);va_end(args);body+=buf;}
};
struct AsyncWebHeader {std::string data; const std::string&value()const{return data;}};
struct AsyncWebServerRequest {
  int verb{HTTP_GET};std::string path{"/"};std::map<std::string,std::string> args;std::map<std::string,AsyncWebHeader> headers;
 const AsyncWebHeader *getHeader(const char*n){auto i=headers.find(n);return i==headers.end()?nullptr:&i->second;}
  std::unique_ptr<AsyncWebServerResponse> response;
  int method()const{return verb;}const std::string& url()const{return path;}
  std::function<void(const char*)> argument_hook;
  std::string arg(const char *name){if(argument_hook)argument_hook(name);return args[name];}
  AsyncResponseStream *beginResponseStream(const char*){return new AsyncResponseStream;}
  AsyncWebServerResponse *beginResponse(int status,const char*,const char *body){auto *r=new AsyncWebServerResponse;r->status=status;r->body=body;return r;}
  AsyncWebServerResponse *beginResponse(int status,const char*,const uint8_t*,size_t){return beginResponse(status,"","gzip-page");}
  void send(AsyncWebServerResponse *r){response.reset(r);}
};
struct AsyncWebHandler {virtual ~AsyncWebHandler()=default;virtual bool canHandle(AsyncWebServerRequest*)const{return false;}virtual void handleRequest(AsyncWebServerRequest*){}virtual bool isRequestHandlerTrivial()const{return true;}};
namespace esphome {
using StringRef=std::string_view;
namespace setup_priority {static constexpr float WIFI=250.0f,AFTER_WIFI=200.0f;}
struct Component {
 bool failed{false},loop_enabled{true};std::vector<std::function<void()>> deferred;
 std::map<std::string,std::function<void()>> timers;
 virtual ~Component()=default;virtual void setup(){}virtual void dump_config(){}virtual void loop(){}virtual float get_setup_priority()const{return 0;}
 void mark_failed(){failed=true;loop_enabled=false;}void disable_loop(){loop_enabled=false;}void enable_loop(){loop_enabled=true;}
 void defer(std::function<void()> f){deferred.push_back(f);}
 void set_timeout(const char *name,unsigned,std::function<void()> f){timers[name]=f;}
 void set_interval(const char *name,unsigned,std::function<void()> f){timers[name]=f;}
 void cancel_interval(const char *name){timers.erase(name);}
 void cancel_timeout(const char *name){timers.erase(name);}
 void drain(){auto list=std::move(deferred);deferred.clear();for(auto &f:list)f();}
 void fire(const char *name){auto f=timers.at(name);timers.erase(name);f();}
};
struct Preferences;
struct ESPPreferenceObject;
struct MockDB {Preferences *owner;};
struct Preferences {
 std::map<uint32_t,std::vector<uint8_t>> data,pending;unsigned writes=0,erases=0;
 bool fail_save=false,fail_sync=false,fail_erase=false;MockDB db{this};
 bool sync(){if(fail_sync)return false;for(auto &[k,v]:pending)data[k]=v;pending.clear();return true;}
 template<class T>ESPPreferenceObject make_preference(uint32_t,bool);
};
inline Preferences preferences;
inline Preferences *global_preferences=&preferences;
struct ESPPreferenceObject {
 uint32_t id{0};
 template<class T>bool save(const T *v){if(preferences.fail_save)return false;++preferences.writes;const auto *p=reinterpret_cast<const uint8_t*>(v);preferences.pending[id]={p,p+sizeof(T)};return true;}
 template<class T>bool load(T *v){auto &m=preferences.pending.count(id)?preferences.pending:preferences.data;auto i=m.find(id);if(i==m.end()||i->second.size()!=sizeof(T))return false;memcpy(v,i->second.data(),sizeof(T));return true;}
};
template<class T>ESPPreferenceObject Preferences::make_preference(uint32_t id,bool){return {id};}
struct Application {unsigned reboots{0};std::string get_name(){return "fpa-appliance";}void safe_reboot(){++reboots;}};
inline Application App;
inline bool random_bytes(uint8_t *p,size_t n){for(size_t i=0;i<n;i++)p[i]=static_cast<uint8_t>(i+1);return true;}
template<size_t N>inline char *format_hex_to(char (&out)[N],const uint8_t *p,size_t n){assert(N>=n*2+1);for(size_t i=0;i<n;i++)snprintf(out+2*i,3,"%02x",p[i]);return out;}
inline const char *get_mac_address_pretty_into_buffer(char *p){strcpy(p,"02:00:00:00:00:01");return p;}
inline void json_escape_into_buffer(char *out,const std::string &in){strcpy(out,in.c_str());}
namespace noise {using psk_t=std::array<uint8_t,32>;struct NoiseContext {static bool is_all_zeros(const psk_t&p){for(auto b:p)if(b)return false;return true;}};}
namespace api {struct SavedNoisePsk{noise::psk_t psk;};struct APIServer:Component{const uint8_t *key=nullptr;void set_noise_psk(const uint8_t *p){key=p;}};inline APIServer server;inline APIServer *global_api_server=&server;}
namespace wifi {
struct SavedWifiSettings{char ssid[33]{};char password[65]{};};
struct Scan {std::string get_ssid()const{return "Test WiFi";}int get_rssi()const{return -40;}};
struct WiFiComponent {bool connected{false};bool is_connected()const{return connected;}unsigned setup_requests{0};int wifi_soft_ap_ip(){return 1;}std::vector<Scan> scans;const auto&get_scan_result(){return scans;}void set_boot_ap_provisioning(bool start){setup_requests+=start;}bool request_ap_provisioning(bool){++setup_requests;return true;}};
inline WiFiComponent wifi;inline WiFiComponent *global_wifi_component=&wifi;
struct ScanResultsLock{explicit ScanResultsLock(WiFiComponent*){}};
inline bool should_show_scan_entry(const std::vector<Scan>&,const Scan&,bool&auth){auth=true;return true;}
}
namespace web_server_base {bool is_origin_allowed(const char*,size_t,const char*,size_t,const char*const*);struct WebServerBase{unsigned refs=0;void init(){++refs;}void deinit(){--refs;}void add_handler_without_auth(AsyncWebHandler*){}};struct CaptiveDNS{void start(int){}void stop(){}void loop(){}};}
}
static constexpr int FDB_NO_ERR=0;
inline int fdb_kv_set_default(esphome::MockDB *db){auto&p=*db->owner;if(p.fail_erase)return -1;p.data.clear();p.pending.clear();++p.erases;return 0;}
