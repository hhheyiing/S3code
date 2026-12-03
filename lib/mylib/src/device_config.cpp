#include <device_config.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <serial_ports.h>
#include <mutex>

#if !ARDUINO_USB_CDC_ON_BOOT
#error USB CDC must be enabled for device provisioning; UART0 is used by actuator 1.
#endif

namespace {
struct LegacyConfig {
  uint32_t version;
  uint32_t id;
  uint8_t ip[4];
};
struct ConfigV2 : LegacyConfig {
  uint8_t serverIP[4] = {192, 168, 1, 121};
};
struct ConfigV3 : ConfigV2 {
#if defined(DEVICE_PROFILE_TEXT) || defined(text)
  char wifiSsid[33] = "CASOASIS";
  uint8_t wifiServerIP[4] = {192, 168, 2, 48};
#else
  char wifiSsid[33] = "NanoAP120";
  uint8_t wifiServerIP[4] = {192, 168, 4, 1};
#endif
  char wifiPassword[64] = "qazwsxedc";
};
struct Config : ConfigV3 {
  uint32_t climberStopSeconds = 5;
};
Config active = {};
Config saved = {};
bool configured = false;
bool storageReady = false;
uint8_t ethernetMac[6] = {};
Preferences preferences;
std::mutex configMutex;
char line[192] = {};
size_t used = 0;
bool overflow = false;
bool restartPending = false;
uint32_t restartScheduledAt = 0;
constexpr uint32_t RESTART_DELAY_MS = 2000;

bool valid(const Config& config) {
  return config.version == 4 &&
      config.climberStopSeconds >= 1 && config.climberStopSeconds <= 300 &&
      memchr(config.wifiSsid, 0, sizeof(config.wifiSsid)) && config.wifiSsid[0] &&
      memchr(config.wifiPassword, 0, sizeof(config.wifiPassword)) &&
      (strlen(config.wifiPassword) == 0 || strlen(config.wifiPassword) >= 8) &&
      config.wifiServerIP[0] > 0 && config.wifiServerIP[0] < 224 &&
      config.wifiServerIP[0] != 127 && config.id >= 1 && config.id <= 65535 &&
      config.ip[0] == 192 && config.ip[1] == 168 && config.ip[2] == 1 &&
      config.ip[3] >= 2 && config.ip[3] <= 254 &&
      config.ip[3] != 119 &&
      config.serverIP[0] == 192 && config.serverIP[1] == 168 &&
      config.serverIP[2] == 1 && config.serverIP[3] >= 2 &&
      config.serverIP[3] <= 254 && config.serverIP[3] != 119 &&
      memcmp(config.ip, config.serverIP, 4) != 0;
}

bool parseIP(const char* text, uint8_t* ip) {
  if (!text) return false;
  for (int i = 0; i < 4; ++i) {
    unsigned value = 0, digits = 0;
    while (*text >= '0' && *text <= '9') {
      value = value * 10 + (*text++ - '0');
      if (++digits > 3 || value > 255) return false;
    }
    if (!digits) return false;
    ip[i] = static_cast<uint8_t>(value);
    if (i < 3 && *text++ != '.') return false;
  }
  return *text == '\0';
}

String configReport(const char* key) {
  JsonDocument response;
  response[key] = "get";
  response["configured"] = configured;
  response["restart_pending"] = restartPending;
  response["storage_ready"] = storageReady;
  response["active_id"] = active.id;
  response["active_ip"] = IPAddress(active.ip).toString();
  response["saved_id"] = saved.id;
  response["saved_ip"] = IPAddress(saved.ip).toString();
  response["active_server_ip"] = IPAddress(active.serverIP).toString();
  response["saved_server_ip"] = IPAddress(saved.serverIP).toString();
  response["active_wifi_ssid"] = active.wifiSsid;
  response["saved_wifi_ssid"] = saved.wifiSsid;
  response["active_wifi_server_ip"] = IPAddress(active.wifiServerIP).toString();
  response["saved_wifi_server_ip"] = IPAddress(saved.wifiServerIP).toString();
  response["active_climber_stop_seconds"] = active.climberStopSeconds;
  response["saved_climber_stop_seconds"] = saved.climberStopSeconds;
  response["backup_server_ip"] = "192.168.1.119";
  response["restart_required"] = saved.climberStopSeconds != active.climberStopSeconds || saved.id != active.id ||
      memcmp(saved.ip, active.ip, sizeof(saved.ip)) != 0 ||
      memcmp(saved.serverIP, active.serverIP, 4) != 0 ||
      strcmp(saved.wifiSsid, active.wifiSsid) != 0 ||
      strcmp(saved.wifiPassword, active.wifiPassword) != 0 ||
      memcmp(saved.wifiServerIP, active.wifiServerIP, 4) != 0;
  char mac[18];
  snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
      ethernetMac[0], ethernetMac[1], ethernetMac[2],
      ethernetMac[3], ethernetMac[4], ethernetMac[5]);
  response["mac"] = mac;
  String output;
  serializeJson(response, output);
  return output;
}

String configCommand(const char* input, const char* key) {
  std::lock_guard<std::mutex> lock(configMutex);
  JsonDocument doc;
  if (deserializeJson(doc, input)) {
    return String("{\"") + key + "\":\"error\",\"reason\":\"invalid_json\"}";
  }
  const char* operation = doc[key] | "";
  if (strcmp(operation, "get") == 0) {
    return configReport(key);
  }
  Config candidate = saved;
  candidate.version = 4;
  if (strcmp(operation, "set") != 0 ||
      (doc["id"].isUnbound() && doc["ip"].isUnbound() && doc["server_ip"].isUnbound() && doc["wifi_ssid"].isUnbound() && doc["wifi_password"].isUnbound() && doc["wifi_server_ip"].isUnbound() && doc["climber_stop_seconds"].isUnbound()) ||
      (!doc["id"].isUnbound() && !doc["id"].is<uint32_t>()) ||
      (!doc["ip"].isUnbound() && (!doc["ip"].is<const char*>() ||
          !parseIP(doc["ip"].as<const char*>(), candidate.ip))) ||
      (!doc["server_ip"].isUnbound() && (!doc["server_ip"].is<const char*>() ||
          !parseIP(doc["server_ip"].as<const char*>(), candidate.serverIP)))) {
    return String("{\"") + key + "\":\"error\",\"reason\":\"invalid_command\"}";
  }
  if (!doc["id"].isUnbound()) candidate.id = doc["id"].as<uint32_t>();
  for (const char* field : {"wifi_ssid", "wifi_password"}) {
    if (doc[field].isUnbound()) continue;
    const char* value = doc[field].is<const char*>() ? doc[field].as<const char*>() : nullptr;
    const size_t capacity = strcmp(field, "wifi_ssid") == 0 ? sizeof(candidate.wifiSsid) : sizeof(candidate.wifiPassword);
    if (!value || strlen(value) >= capacity || (strcmp(field, "wifi_ssid") == 0 && !*value))
      return String("{\"") + key + "\":\"error\",\"reason\":\"invalid_wifi_config\"}";
    if (*value) strcpy(strcmp(field, "wifi_ssid") == 0 ? candidate.wifiSsid : candidate.wifiPassword, value);
  }
  if (!doc["wifi_server_ip"].isUnbound() &&
      (!doc["wifi_server_ip"].is<const char*>() || !parseIP(doc["wifi_server_ip"], candidate.wifiServerIP)))
    return String("{\"") + key + "\":\"error\",\"reason\":\"invalid_wifi_server_ip\"}";
  if (!doc["climber_stop_seconds"].isUnbound()) {
    if (!doc["climber_stop_seconds"].is<uint32_t>() ||
        doc["climber_stop_seconds"].as<uint32_t>() < 1 ||
        doc["climber_stop_seconds"].as<uint32_t>() > 300)
      return String("{\"") + key + "\":\"error\",\"reason\":\"invalid_climber_stop_seconds\"}";
    candidate.climberStopSeconds = doc["climber_stop_seconds"].as<uint32_t>();
  }
  if (!valid(candidate)) {
    return String("{\"") + key + "\":\"error\",\"reason\":\"invalid_id_or_ip\"}";
  }
  // One NVS blob keeps ID and address together across interrupted writes.
  if (!storageReady || preferences.putBytes("config", &candidate, sizeof(candidate)) != sizeof(candidate)) {
    return String("{\"") + key + "\":\"error\",\"reason\":\"save_failed\"}";
  }
  saved = candidate;
  restartPending = true;
  restartScheduledAt = millis();
  return String("{\"") + key + "\":\"saved\",\"apply\":\"auto_restart\",\"restart_in_ms\":2000}\n" + configReport(key);
}
}  // namespace

bool deviceConfigBegin() {
  // Use the factory-derived Ethernet MAC, distinct from the WiFi interface MAC.
  if (esp_read_mac(ethernetMac, ESP_MAC_ETH) != ESP_OK) return false;
  storageReady = preferences.begin("pcb-config", false);
  if (storageReady) {
    Config candidate = {};
    bool loaded = false;
    const size_t length = preferences.getBytesLength("config");
    if (length == sizeof(Config)) {
      loaded = preferences.getBytes("config", &candidate, sizeof(candidate)) == sizeof(candidate);
    } else if (length == sizeof(ConfigV3)) {
      ConfigV3 legacy = {};
      if (preferences.getBytes("config", &legacy, sizeof(legacy)) == sizeof(legacy) && legacy.version == 3) {
        static_cast<ConfigV3&>(candidate) = legacy;
        candidate.version = 4;
        loaded = true;
      }
    } else if (length == sizeof(ConfigV2)) {
      ConfigV2 legacy = {};
      if (preferences.getBytes("config", &legacy, sizeof(legacy)) == sizeof(legacy) && legacy.version == 2) {
        static_cast<ConfigV2&>(candidate) = legacy;
        candidate.version = 4;
        loaded = true;
      }
    } else if (length == sizeof(LegacyConfig)) {
      LegacyConfig legacy = {};
      if (preferences.getBytes("config", &legacy, sizeof(legacy)) == sizeof(legacy) && legacy.version == 1) {
        // Keep existing ID/IP; older records used the fixed primary server .121.
        candidate.version = 4;
        candidate.id = legacy.id;
        memcpy(candidate.ip, legacy.ip, 4);
        loaded = true;
      }
    }
    if (loaded && valid(candidate)) {
      active = saved = candidate;
      configured = true;
    }
  }
  DEBUG_SERIAL.println(configReport("usb_config"));
  return configured;
}

void deviceConfigLoop() {
  // Bound USB work so actuator control and watchdog servicing remain responsive.
  for (size_t budget = 0; budget < 64 && DEBUG_SERIAL.available(); ++budget) {
    const char c = static_cast<char>(DEBUG_SERIAL.read());
    if (c == '\r') continue;
    if (c == '\n') {
      if (overflow) DEBUG_SERIAL.println("{\"usb_config\":\"error\",\"reason\":\"line_too_long\"}");
      else if (used) { line[used] = '\0'; DEBUG_SERIAL.println(configCommand(line, "usb_config")); }
      used = 0;
      overflow = false;
    } else if (!overflow) {
      if (used < sizeof(line) - 1) line[used++] = c;
      else overflow = true;
    }
  }
}

int deviceId() { return static_cast<int>(active.id); }
IPAddress deviceServerIP() { return IPAddress(active.serverIP); }
IPAddress deviceIP() { std::lock_guard<std::mutex> lock(configMutex); return IPAddress(active.ip); }
void deviceMac(uint8_t* mac) { memcpy(mac, ethernetMac, sizeof(ethernetMac)); }

bool handleDeviceConfigCommand(const char* input, bool managementConnection, String& response) {
  JsonDocument doc;
  if (deserializeJson(doc, input) || doc["device_config"].isUnbound()) return false;
  if (!managementConnection) {
    response = "{\"device_config\":\"error\",\"reason\":\"forbidden\"}";
  } else {
    response = configCommand(input, "device_config");
  }
  return true;
}

bool deviceIsConfigured() { return configured; }
void deviceSetTemporaryIP(IPAddress ip) {
  std::lock_guard<std::mutex> lock(configMutex);
  for (int i=0;i<4;++i) active.ip[i]=ip[i];
}
String deviceManagementReport() {
  std::lock_guard<std::mutex> lock(configMutex);
  return configReport("device_config");
}

bool deviceRestartPending() {
  std::lock_guard<std::mutex> lock(configMutex);
  return restartPending;
}
bool deviceRestartDue() {
  std::lock_guard<std::mutex> lock(configMutex);
  return restartPending && millis() - restartScheduledAt >= RESTART_DELAY_MS;
}

String deviceWifiSsid() { return String(active.wifiSsid); }
String deviceWifiPassword() { return String(active.wifiPassword); }
IPAddress deviceWifiServerIP() { return IPAddress(active.wifiServerIP); }
String deviceSaveConfig(const char* input) { return configCommand(input, "device_config"); }
void deviceScheduleRestart() {
  std::lock_guard<std::mutex> lock(configMutex);
  if (!restartPending) { restartPending = true; restartScheduledAt = millis(); }
}

uint32_t deviceClimberStopTimeoutMs() { return active.climberStopSeconds * 1000U; }
