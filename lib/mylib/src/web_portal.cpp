#include <web_portal.h>
#include <WebServer.h>
#include <atomic>
#include <esp_ota_ops.h>
#include <mbedtls/base64.h>
#include <DNSServer.h>
#include <WiFi.h>
#include <ArduinoJson.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <esp_netif_sta_list.h>
#include <lwip/sockets.h>
#include <errno.h>
#include <device_config.h>
#include <network_queue.h>
#include <control_command.h>
#include <ap_network.h>
#include <http_gate.h>
#include <serial_ports.h>
#include <web_page.h>

namespace {
// Read TCP fragments into bounded buffers. MSG_PEEK on lwIP need not span
// multiple receive buffers; waiting for a whole request that way can stall forever.
// Idle browser preconnections get their own slot, never the sole parser slot.
class RequestClient : public WiFiClient {
  const uint8_t* data;
  size_t length, position=0;
 public:
  RequestClient(const WiFiClient& socket, const char* bytes, size_t size)
      : WiFiClient(socket),data(reinterpret_cast<const uint8_t*>(bytes)),length(size) {}
  int available() override { return length-position; }
  int read() override { return position<length ? data[position++] : -1; }
  int peek() override { return position<length ? data[position] : -1; }
  void flush() override { position=length; }
};
class BoundedWebServer : public WebServer {
  struct Pending {
    WiFiClient socket;
    uint32_t acceptedAt=0;
    HttpRequestBuffer request;
  } pending[4];
  size_t first=0;
 public:
  BoundedWebServer():WebServer(80){}
  void handleClient() override {
    for(auto& slot:pending) if(slot.socket.fd()<0) {
      slot.socket=_server.available();
      if(slot.socket.fd()<0)break;
      slot.acceptedAt=millis();slot.request.clear();
      slot.socket.setTimeout(1);slot.socket.setNoDelay(true);
      if(slot.socket.localIP()!=WiFi.softAPIP())slot.socket.stop();
      break;
    }
    for(size_t n=0;n<4;++n) {
      auto& slot=pending[(first+n)%4];
      if(slot.socket.fd()<0)continue;
      int count=recv(slot.socket.fd(),slot.request.writePointer(),slot.request.remaining(),MSG_DONTWAIT);
      if(count<0 && errno!=EWOULDBLOCK && errno!=EAGAIN){slot.socket.stop();continue;}
      if(count==0){slot.socket.stop();continue;}
      if(count>0)slot.request.commit(count);
      int result=slot.request.inspect();
      if(!result && millis()-slot.acceptedAt<=1200)continue;
      if(result==1) {
        _currentClient=slot.socket;
        RequestClient buffered(slot.socket,slot.request.data(),slot.request.size());
        _hostHeader="";
        if(_parseRequest(buffered)) {
          _contentLength=CONTENT_LENGTH_NOT_SET;
          _handleRequest();
        }
        _currentClient=WiFiClient();
        _currentUpload.reset();_currentRaw.reset();
      } else if(result) {
        slot.socket.printf("HTTP/1.1 %d Rejected\r\nConnection: close\r\nContent-Length: 0\r\n\r\n",-result);
      }
      slot.socket.stop();slot.request.clear();
    }
    first=(first+1)%4;
  }
};
BoundedWebServer http;
DNSServer dns;
String apName;
IPAddress apIP(192,168,4,1);
bool staPaused=false, apReady=false, txPowerSet=false;
uint32_t lastWifiAttempt=0, wifiRetryMs=6000, lastNetworkCheck=0;
struct Session { char token[33]={}; uint32_t id=0,lastSeen=0; } sessions[4];
uint32_t nextSession=0;

uint32_t packed(IPAddress ip) { return ipv4(ip[0],ip[1],ip[2],ip[3]); }
IPAddress unpacked(uint32_t n) { return IPAddress(n>>24,(n>>16)&255,(n>>8)&255,n&255); }
void reply(int code, const char* reason) {
  JsonDocument d; d["status"]=code<300?"ok":"error";d["reason"]=reason;
  String body;serializeJson(d,body);http.sendHeader("Cache-Control","no-store");http.send(code,"application/json",body);
}
void jsonReply(JsonDocument& d) {
  String body;serializeJson(d,body);http.sendHeader("Cache-Control","no-store");http.send(200,"application/json",body);
}
bool canonicalHost() { return http.hostHeader()==apIP.toString() || http.hostHeader()==apIP.toString()+":80"; }
bool localRequest() {
  if (http.client().localIP()!=apIP || !canonicalHost()) { reply(403,"ap_only");return false; }
  return true;
}
Session* authorize() {
  if (!localRequest()) return nullptr;
  String origin=http.header("Origin");
  if (origin!="http://"+http.hostHeader()) { reply(403,"origin_required");return nullptr; }
  String token=http.header("X-Session-Token");
  for(auto& s:sessions) if (s.id && token==s.token && millis()-s.lastSeen<1800000) {
    s.lastSeen=millis();return &s;
  }
  reply(403,"session_expired");return nullptr;
}
bool readJson(JsonDocument& d) {
  if(deserializeJson(d,http.arg("plain"),DeserializationOption::NestingLimit(4)) || !d.is<JsonObject>()) {
    reply(400,"invalid_json");return false;
  }
  return true;
}
// The main loop acknowledges the stop before the first flash write. Keep motion
// inhibited until reboot, including after an interrupted upload.
std::atomic<bool> otaMaintenance{false}, otaStopped{false};
esp_ota_handle_t otaHandle = 0;
const esp_partition_t* otaPartition = nullptr;
uint32_t otaOwner = 0, otaSize = 0, otaOffset = 0, otaLastSeen = 0;
void abortUpload() {
  if (otaOwner) esp_ota_abort(otaHandle);
  otaOwner = 0;
}
void otaRoute() {
  Session* session = authorize();
  if (!session) return;
  if (deviceRestartPending()) { reply(409,"restart_pending"); return; }
  JsonDocument d;
  if (!readJson(d)) return;
  const char* action = d["action"] | "";
  if (!strcmp(action,"begin")) {
    if (otaOwner) { reply(409,"ota_busy"); return; }
    otaPartition = esp_ota_get_next_update_partition(nullptr);
    if (!otaPartition || !d["size"].is<uint32_t>() || d["size"].as<uint32_t>() < 32 ||
        d["size"].as<uint32_t>() > otaPartition->size) { reply(400,"ota_size"); return; }
    otaMaintenance.store(true);
    for (int i=0; i<100 && !otaStopped.load(); ++i) vTaskDelay(pdMS_TO_TICKS(10));
    if (!otaStopped.load() || esp_ota_begin(otaPartition,OTA_WITH_SEQUENTIAL_WRITES,&otaHandle)!=ESP_OK) {
      reply(503,"ota_start_failed"); return;
    }
    otaOwner=session->id; otaSize=d["size"]; otaOffset=0; otaLastSeen=millis();
    reply(200,"ready"); return;
  }
  if (!otaOwner || otaOwner!=session->id) { reply(409,"ota_session"); return; }
  otaLastSeen=millis();
  if (!strcmp(action,"abort")) { abortUpload(); reply(200,"aborted"); return; }
  if (!strcmp(action,"write")) {
    const char* encoded=d["data"] | "";
    uint8_t chunk[672]; size_t count=0;
    if (!d["offset"].is<uint32_t>() || d["offset"].as<uint32_t>()!=otaOffset ||
        mbedtls_base64_decode(chunk,sizeof(chunk),&count,reinterpret_cast<const uint8_t*>(encoded),strlen(encoded)) ||
        !count || count>otaSize-otaOffset || esp_ota_write(otaHandle,chunk,count)!=ESP_OK) {
      abortUpload(); reply(400,"ota_write_failed"); return;
    }
    otaOffset+=count; reply(200,"written"); return;
  }
  if (!strcmp(action,"finish") && otaOffset==otaSize) {
    otaOwner=0; // esp_ota_end releases the handle, including on validation errors.
    if (esp_ota_end(otaHandle)!=ESP_OK || esp_ota_set_boot_partition(otaPartition)!=ESP_OK) {
      reply(400,"ota_invalid"); return;
    }
    deviceScheduleRestart(); reply(200,"restart_scheduled"); return;
  }
  reply(400,"ota_incomplete");
}
void sessionRoute() {
  if(!localRequest())return;
  // Tokens cannot be fetched cross-origin: exact Host, no CORS, no browser caching.
  size_t slot=4;
  for(size_t i=0;i<4;++i) if(!sessions[i].id || millis()-sessions[i].lastSeen>10000){slot=i;break;}
  if(slot==4){reply(503,"too_many_sessions");return;}
  auto& s=sessions[slot];
  snprintf(s.token,sizeof(s.token),"%08lx%08lx%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random());
  s.id=++nextSession;if(!s.id)s.id=++nextSession;s.lastSeen=millis();registerWebSession(slot,s.id);
  JsonDocument d;d["token"]=s.token;jsonReply(d);
}
void statusRoute() {
  if(!localRequest())return;
  JsonDocument d;deserializeJson(d,deviceManagementReport());
  const auto status=getNetworkStatusSnapshot();const auto links=getNetworkLinkSnapshot();
  d["phone_rssi_dbm"]=nullptr;
  wifi_sta_list_t stations = {};
  esp_netif_sta_list_t addresses = {};
  if (esp_wifi_ap_get_sta_list(&stations)==ESP_OK && esp_netif_get_sta_list(&stations,&addresses)==ESP_OK) {
    const IPAddress remote=http.client().remoteIP();
    for (int i=0;i<addresses.num;++i) if (IPAddress(addresses.sta[i].ip.addr)==remote) {
      for (int j=0;j<stations.num;++j) if (!memcmp(addresses.sta[i].mac,stations.sta[j].mac,6))
        d["phone_rssi_dbm"]=stations.sta[j].rssi;
    }
  }
  int8_t power=0;
  d["tx_power_set"]=txPowerSet;
  if(esp_wifi_get_max_tx_power(&power)==ESP_OK)d["tx_power_dbm"]=power*0.25f;
  else d["tx_power_dbm"]=nullptr;
  d["uptime_ms"]=millis();d["ap_ssid"]=apName;d["ap_ip"]=apIP.toString();d["ap_ready"]=apReady;
  d["wifi_connected"]=WiFi.status()==WL_CONNECTED;d["wifi_ip"]=WiFi.localIP().toString();d["wifi_paused"]=staPaused;
  d["wifi_tcp"]=links.wifiTcp;d["ethernet_link"]=links.ethernetLink;d["ethernet_tcp"]=links.ethernetTcp;d["management_tcp"]=links.managementTcp;
  d["ota_maintenance"]=otaMaintenance.load();
  d["control_ready"]=!otaMaintenance.load() && controlReady() && !deviceRestartPending();
  auto c=d["climber"].to<JsonObject>();c["connected"]=status.climberConnected;
  c["speed"]=status.commandSpeed;c["power"]=status.commandPower;
  c["direction"]=status.climberState==1?"up":status.climberState==2?"down":"stop";
  if(status.climberConnected){c["pwm"]=status.pwm;c["pwm_max"]=status.pwmMax;c["voltage"]=status.voltage;c["current"]=status.current;c["actual_power"]=status.actualPower;c["fault"]=status.climberFault;}
  else { c["pwm"]=nullptr;c["pwm_max"]=nullptr;c["voltage"]=nullptr;c["current"]=nullptr;c["actual_power"]=nullptr;c["fault"]=nullptr; }
  c["response_age_ms"]=status.climberResponseAgeMs;d["pulse_count"]=status.pulseCount;d["pulse_speed"]=status.pulseSpeed;
  auto a=d["actuators"].to<JsonArray>();
  for(auto& g:status.ganzi){auto o=a.add<JsonObject>();o["connected"]=g.connected;
    if(g.connected && g.distanceValid)o["distance"]=g.distance;else o["distance"]=nullptr;
    if(g.connected && g.errorCodeValid)o["error"]=g.errorCode;else o["error"]=nullptr;
  }
  jsonReply(d);
}
void configRoute() {
  if(!authorize())return;
  if(otaMaintenance.load()){reply(409,"ota_busy");return;}
  if(deviceRestartPending()){reply(409,"restart_pending");return;}
  JsonDocument d;if(!readJson(d))return;
  for(JsonPair kv:d.as<JsonObject>()) {
    const char* k=kv.key().c_str();
    if(strcmp(k,"id") && strcmp(k,"ip") && strcmp(k,"server_ip") && strcmp(k,"wifi_ssid") && strcmp(k,"wifi_password") && strcmp(k,"wifi_server_ip") && strcmp(k,"climber_stop_seconds")) { reply(400,"unknown_field");return; }
  }
  d["device_config"]="set";String input;serializeJson(d,input);
  String result=deviceSaveConfig(input.c_str());
  JsonDocument response;deserializeJson(response,result);
  if (!strcmp(response["device_config"] | "", "saved")) { requestControlStop(7); reply(200,"saved_auto_restart"); }
  else { reply(400,response["reason"]|"save_failed"); }
}
void commandRoute() {
  Session* s=authorize();if(!s)return;
  if(otaMaintenance.load() || !controlReady() || deviceRestartPending()){reply(409,"control_unavailable");return;}
  JsonDocument input,output;if(!readJson(input))return;
  uint8_t mask=0;if(!webCommand(input,output,mask)){reply(400,"invalid_command");return;}
  heartbeatWebSession(s->id);
  if(mask){requestControlStop(mask);reply(202,"stop_requested");return;}
  String json;serializeJson(output,json);
  if(!enqueueNetworkCommand(NetworkSource::WEB,json.c_str(),s->id)){reply(503,"queue_full");return;}
  reply(202,"accepted");
}
void redirectPortal() {
  http.sendHeader("Location","http://"+apIP.toString()+"/");http.sendHeader("Cache-Control","no-store");http.send(302,"text/plain","");
}
void startAP(IPAddress ip) {
  dns.stop();WiFi.enableAP(false);apIP=ip;
  apReady=WiFi.softAPConfig(apIP,apIP,IPAddress(255,255,255,0)) && WiFi.softAP(apName.c_str(),"qazwsxedc",1,false,4);
  txPowerSet=WiFi.setTxPower(WIFI_POWER_19_5dBm);
  if(apReady)dns.start(53,"*",apIP);
  DEBUG_SERIAL.printf("[Web] AP %s http://%s (%s)\n",apName.c_str(),apIP.toString().c_str(),apReady?"ready":"failed");
}
void networkLoop() {
  if(millis()-lastNetworkCheck<250)return;
  lastNetworkCheck=millis();
  if(WiFi.status()==WL_CONNECTED) {
    wifiRetryMs=6000;
    const uint32_t selected=selectApAddress(packed(apIP),packed(WiFi.localIP()),packed(WiFi.subnetMask()));
    if(!selected) {
      staPaused=true;WiFi.setAutoReconnect(false);WiFi.disconnect(false,false);
      DEBUG_SERIAL.println("[Web] no non-overlapping AP subnet; STA paused until restart");
    } else if(selected!=packed(apIP)) startAP(unpacked(selected));
  } else if(!staPaused && millis()-lastWifiAttempt>=wifiRetryMs) {
    lastWifiAttempt=millis();
    wifiRetryMs=wifiRetryMs<30000 ? wifiRetryMs*2 : 60000;
    WiFi.begin(deviceWifiSsid().c_str(),deviceWifiPassword().c_str());
  }
}
void webTask(void*) {
  for(;;){if(otaOwner && millis()-otaLastSeen>30000)abortUpload();networkLoop();dns.processNextRequest();http.handleClient();vTaskDelay(pdMS_TO_TICKS(2));}
}
} // namespace
bool webPortalBegin() {
  uint8_t mac[6];deviceMac(mac);char name[33];
  if(deviceIsConfigured())snprintf(name,sizeof(name),"Climber-%d-%02X%02X%02X",deviceId(),mac[3],mac[4],mac[5]);
  else snprintf(name,sizeof(name),"Climber-NEW-%02X%02X%02X",mac[3],mac[4],mac[5]);
  apName=name;WiFi.persistent(false);WiFi.mode(WIFI_AP_STA);WiFi.setSleep(false);WiFi.setAutoReconnect(false);
  startAP(apIP);WiFi.begin(deviceWifiSsid().c_str(),deviceWifiPassword().c_str());lastWifiAttempt=millis();
  const char* headers[]={"Origin","X-Session-Token"};http.collectHeaders(headers,2);
  http.on("/",HTTP_GET,[]{if(!canonicalHost()){redirectPortal();return;}if(localRequest()){http.sendHeader("Cache-Control","no-store");http.sendHeader("X-Frame-Options","DENY");http.send_P(200,"text/html; charset=utf-8",WEB_PAGE);}});
  http.on("/api/ota",HTTP_POST,otaRoute);
  http.on("/api/session",HTTP_GET,sessionRoute);
  http.on("/api/status",HTTP_GET,statusRoute);
  http.on("/api/config",HTTP_GET,[]{if(localRequest()){http.sendHeader("Cache-Control","no-store");http.send(200,"application/json",deviceManagementReport());}});
  http.on("/api/config",HTTP_POST,configRoute);
  http.on("/api/command",HTTP_POST,commandRoute);
  http.on("/api/heartbeat",HTTP_POST,[]{auto s=authorize();if(s){heartbeatWebSession(s->id);reply(200,"alive");}});
  http.on("/api/stop",HTTP_POST,[]{if(authorize()){requestControlStop(7);reply(202,"stop_requested");}});
  http.on("/api/restart",HTTP_POST,[]{if(authorize()){deviceScheduleRestart();requestControlStop(7);reply(202,"restart_scheduled");}});
  http.onNotFound([]{if(http.method()==HTTP_GET && !http.uri().startsWith("/api/"))redirectPortal();else reply(404,"not_found");});
  http.begin();
  if(xTaskCreatePinnedToCore(webTask,"WebPortal",12288,nullptr,1,nullptr,0)!=pdPASS){http.stop();dns.stop();return false;}
  return apReady;
}

bool webOtaMaintenance() { return otaMaintenance.load(); }
void webOtaStopped() { otaStopped.store(true); }
