#include "captive_portal.h"
#include "commissioning_validation.h"
#include <iostream>
using namespace esphome;
using namespace esphome::captive_portal;
using Portal=CaptivePortal;
std::string token(Portal&p){AsyncWebServerRequest r;r.path="/config.json";p.handleRequest(&r);const auto&body=r.response->body;auto start=body.find("\"token\":\"")+9;auto end=body.find('"',start);return body.substr(start,end-start);}
constexpr uint32_t KEY=88491486, WIFI=88491487;
std::string hexkey(char c){return std::string(64,c);}
void clear(){preferences=Preferences{};preferences.db.owner=&preferences;api::server=api::APIServer{};api::global_api_server=&api::server;App.reboots=0;wifi::wifi=wifi::WiFiComponent{};}
void seed(char c='1'){api::SavedNoisePsk key{};assert(decode_phone_key(hexkey(c),key.psk));preferences.make_preference<api::SavedNoisePsk>(KEY,true).save(&key);preferences.sync();}
std::vector<uint8_t> stored(uint32_t id){return preferences.data.at(id);}
AsyncWebServerRequest request(Portal&p,bool reset=false){AsyncWebServerRequest r;r.verb=HTTP_POST;r.path=reset?"/factory-reset":"/wifisave";r.args={{"token",token(p)},{"ssid","Home"},{"psk","test-password"},{"key",hexkey('2')},{"saved_key","yes"},{"confirm","RESET"}};return r;}
struct Fixture{web_server_base::WebServerBase base;Component ota;Portal portal{&base};Fixture(){portal.set_ota(&ota);portal.setup();portal.start();}};
void wifi_retry_test() {
  clear();
  seed();
  const auto original_key = stored(KEY);
  {
    Fixture f;
    assert(!f.portal.timers.count("retry_wifi_setup"));
    auto save = request(f.portal);
    save.args.erase("key");
    f.portal.handleRequest(&save);
    f.portal.drain();
    assert(save.response->status == 202);
  }
  {
    Fixture f;
    f.portal.end();
    assert(!wifi::wifi.connected);
    f.portal.fire("retry_wifi_setup");
    assert(wifi::wifi.setup_requests == 1 && !f.portal.timers.count("retry_wifi_setup"));
    assert(stored(KEY) == original_key);
    f.portal.start();
    auto retry = request(f.portal);
    retry.args.erase("key");
    retry.args["psk"] = "corrected-password";
    f.portal.handleRequest(&retry);
    f.portal.drain();
    assert(retry.response->status == 202);
  }
  {
    Fixture f;
    wifi::wifi.connected = true;
    f.portal.fire("confirm_wifi_join");
    assert(!f.portal.timers.count("retry_wifi_setup") && stored(KEY) == original_key);
  }
  wifi::wifi.connected = false;
  Fixture later;
  assert(!later.portal.timers.count("retry_wifi_setup"));
}

int main(){
 wifi_retry_test();
 std::array<uint8_t,32> key{};assert(decode_phone_key(hexkey('a'),key)&&key[0]==0xaa);assert(!decode_phone_key(hexkey('0'),key));assert(!decode_phone_key(hexkey('g'),key));assert(!decode_phone_key("1234",key));
 assert(valid_phone_wifi("Open",""));assert(valid_phone_wifi("Home","12345678"));assert(valid_phone_wifi("Home",hexkey('a')));assert(!valid_phone_wifi("Home",hexkey('z')));assert(!valid_phone_wifi("","12345678"));assert(!valid_phone_wifi(std::string(33,'a'),""));assert(!valid_phone_wifi(std::string("bad\0ssid",8),""));assert(!valid_phone_wifi("Home","short"));
 clear();{Fixture f;assert(f.portal.get_setup_priority()>setup_priority::WIFI);assert(!f.portal.isRequestHandlerTrivial());assert(api::server.failed&&f.ota.failed);assert(wifi::wifi.setup_requests==1);assert(preferences.data.empty());}
 clear();seed();{Fixture f;assert(!api::server.failed&&!f.ota.failed);assert(api::server.key[0]==0x11);AsyncWebServerRequest cfg;cfg.path="/config.json";f.portal.handleRequest(&cfg);assert(cfg.response->body.find("\"paired\":true")!=std::string::npos);assert(cfg.response->body.find(hexkey('1'))==std::string::npos);assert(cfg.response->headers.at("Cache-Control")=="no-store");}
 clear();{Fixture f;AsyncWebServerRequest r;r.path="/config.json";r.headers["Origin"].data="https://untrusted.example";r.headers["Host"].data="192.168.4.1";f.portal.handleRequest(&r);assert(r.response->status==403);r.headers["Origin"].data="http://192.168.4.1";f.portal.handleRequest(&r);assert(r.response->status==200);f.portal.end();f.portal.handleRequest(&r);assert(r.response->status==404);}
 clear();{Fixture f;auto r=request(f.portal);r.verb=HTTP_GET;f.portal.handleRequest(&r);assert(r.response->status==405);r.verb=HTTP_POST;r.args["token"]="wrong";f.portal.handleRequest(&r);assert(r.response->status==403);assert(preferences.data.empty());r=request(f.portal);r.args["saved_key"]="no";f.portal.handleRequest(&r);assert(r.response->status==400);r=request(f.portal);r.args["key"]=hexkey('0');f.portal.handleRequest(&r);assert(r.response->status==400);r=request(f.portal);r.args["ssid"]=std::string("bad\0name",8);f.portal.handleRequest(&r);assert(r.response->status==400);}
 clear();{Fixture f;auto r=request(f.portal);f.portal.handleRequest(&r);assert(r.response->status==202&&preferences.data.empty());auto again=request(f.portal);f.portal.handleRequest(&again);assert(again.response->status==409);f.portal.drain();assert(stored(KEY)[0]==0x22&&stored(WIFI)[0]=='H');assert(api::server.failed);f.portal.fire("phone_reboot");assert(App.reboots==1);}
 clear();seed();{Fixture f;auto old=stored(KEY);auto r=request(f.portal);f.portal.handleRequest(&r);assert(r.response->status==409);r.args.erase("key");f.portal.handleRequest(&r);assert(r.response->status==202);f.portal.drain();assert(stored(KEY)==old&&stored(WIFI)[0]=='H');f.portal.end();assert(!f.portal.canHandle(&r));f.portal.start();r.args["token"]="expired";f.portal.handleRequest(&r);assert(r.response->status==403);}
 clear();{Fixture f;auto r=request(f.portal);f.portal.handleRequest(&r);f.portal.end();f.portal.drain();assert(preferences.data.empty()&&App.reboots==0);}
 clear();{Fixture f;preferences.fail_save=true;auto r=request(f.portal);f.portal.handleRequest(&r);f.portal.drain();assert(preferences.data.empty()&&App.reboots==0&&api::server.failed);}
 clear();{Fixture f;preferences.fail_sync=true;auto r=request(f.portal);f.portal.handleRequest(&r);f.portal.drain();assert(preferences.data.empty()&&App.reboots==0&&api::server.failed);}
 clear();seed();{Fixture f;auto r=request(f.portal,true);r.args["confirm"]="no";f.portal.handleRequest(&r);assert(r.response->status==400&&preferences.erases==0);r.args["confirm"]="RESET";f.portal.handleRequest(&r);assert(r.response->status==202);f.portal.drain();assert(preferences.erases==1&&preferences.data.empty()&&api::server.failed&&f.ota.failed);f.portal.fire("phone_reboot");assert(App.reboots==1);}
 // A fresh boot after factory reset accepts a different key; ordinary boots retain it.
 {api::server=api::APIServer{};Fixture f;assert(api::server.failed);auto r=request(f.portal);r.args["key"]=hexkey('3');f.portal.handleRequest(&r);f.portal.drain();assert(stored(KEY)[0]==0x33);}
 {api::server=api::APIServer{};Fixture f;assert(!api::server.failed&&api::server.key[0]==0x33);}
 clear();seed();{Fixture f;auto old=stored(KEY);preferences.fail_erase=true;auto r=request(f.portal,true);f.portal.handleRequest(&r);f.portal.drain();assert(stored(KEY)==old&&App.reboots==0);}
 clear();api::global_api_server=nullptr;{Fixture f;assert(f.ota.failed);assert(wifi::wifi.setup_requests==1);auto r=request(f.portal);f.portal.handleRequest(&r);f.portal.drain();assert(stored(KEY)[0]==0x22);}
 clear();seed();api::global_api_server=nullptr;{Fixture f;assert(!f.ota.failed);auto r=request(f.portal,true);f.portal.handleRequest(&r);f.portal.drain();assert(preferences.data.empty()&&f.ota.failed);}
 // A close/reopen between token validation and deferred scheduling must not
 // authorize an old request against the new window, for either save or reset.
 clear();{Fixture f;auto r=request(f.portal);bool changed=false;r.argument_hook=[&](const char *name){if(!changed&&std::strcmp(name,"ssid")==0){changed=true;f.portal.end();f.portal.start();}};f.portal.handleRequest(&r);assert(changed&&r.response->status==202);f.portal.drain();assert(preferences.data.empty()&&App.reboots==0);}
 clear();seed();{Fixture f;auto old=stored(KEY);auto r=request(f.portal,true);bool changed=false;r.argument_hook=[&](const char *name){if(!changed&&std::strcmp(name,"confirm")==0){changed=true;f.portal.end();f.portal.start();}};f.portal.handleRequest(&r);assert(changed&&r.response->status==202);f.portal.drain();assert(stored(KEY)==old&&preferences.erases==0&&App.reboots==0);}
 std::cout<<"PASS: commissioning validation, initial/repeated/safe-mode boot, API/OTA gating, POST/session guards, replay rejection, key persistence, factory rotation and storage failures\n";
}
