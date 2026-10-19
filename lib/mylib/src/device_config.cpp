#include <device_config.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <serial_ports.h>

#if !ARDUINO_USB_CDC_ON_BOOT
#error USB CDC must be enabled for device provisioning; UART0 is used by actuator 1.
#endif

namespace {
struct Config {
  uint32_t version;
  uint32_t id;
  uint8_t ip[4];
};
Config active = {};
Config saved = {};
bool configured = false;
bool storageReady = false;
uint8_t ethernetMac[6] = {};
Preferences preferences;
char line[192] = {};
size_t used = 0;
bool overflow = false;

bool valid(const Config& config) {
  return config.version == 1 && config.id >= 1 && config.id <= 65535 &&
      config.ip[0] == 192 && config.ip[1] == 168 && config.ip[2] == 1 &&
      config.ip[3] >= 2 && config.ip[3] <= 254 &&
      config.ip[3] != 119 && config.ip[3] != 121;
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

void show() {
  JsonDocument response;
  response["usb_config"] = "get";
  response["configured"] = configured;
  response["storage_ready"] = storageReady;
  response["active_id"] = active.id;
  response["active_ip"] = IPAddress(active.ip).toString();
  response["saved_id"] = saved.id;
  response["saved_ip"] = IPAddress(saved.ip).toString();
  response["restart_required"] = saved.id != active.id ||
      memcmp(saved.ip, active.ip, sizeof(saved.ip)) != 0;
  char mac[18];
  snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
      ethernetMac[0], ethernetMac[1], ethernetMac[2],
      ethernetMac[3], ethernetMac[4], ethernetMac[5]);
  response["mac"] = mac;
  String output;
  serializeJson(response, output);
  DEBUG_SERIAL.println(output);
}

void command() {
  JsonDocument doc;
  if (deserializeJson(doc, line)) {
    DEBUG_SERIAL.println("{\"usb_config\":\"error\",\"reason\":\"invalid_json\"}");
    return;
  }
  const char* operation = doc["usb_config"] | "";
  if (strcmp(operation, "get") == 0) {
    show();
    return;
  }
  Config candidate = {};
  candidate.version = 1;
  if (strcmp(operation, "set") != 0 || !doc["id"].is<uint32_t>() ||
      !doc["ip"].is<const char*>() ||
      !parseIP(doc["ip"].as<const char*>(), candidate.ip)) {
    DEBUG_SERIAL.println("{\"usb_config\":\"error\",\"reason\":\"invalid_command\"}");
    return;
  }
  candidate.id = doc["id"].as<uint32_t>();
  if (!valid(candidate)) {
    DEBUG_SERIAL.println("{\"usb_config\":\"error\",\"reason\":\"invalid_id_or_ip\"}");
    return;
  }
  // One NVS blob keeps ID and address together across interrupted writes.
  if (!storageReady || preferences.putBytes("config", &candidate, sizeof(candidate)) != sizeof(candidate)) {
    DEBUG_SERIAL.println("{\"usb_config\":\"error\",\"reason\":\"save_failed\"}");
    return;
  }
  saved = candidate;
  DEBUG_SERIAL.println("{\"usb_config\":\"saved\",\"apply\":\"manual_restart\"}");
  show();
}
}  // namespace

bool deviceConfigBegin() {
  // Use the factory-derived Ethernet MAC, distinct from the WiFi interface MAC.
  if (esp_read_mac(ethernetMac, ESP_MAC_ETH) != ESP_OK) return false;
  storageReady = preferences.begin("pcb-config", false);
  if (storageReady && preferences.getBytesLength("config") == sizeof(Config)) {
    Config candidate = {};
    if (preferences.getBytes("config", &candidate, sizeof(candidate)) == sizeof(candidate) && valid(candidate)) {
      active = saved = candidate;
      configured = true;
    }
  }
  show();
  return configured;
}

void deviceConfigLoop() {
  // Bound USB work so actuator control and watchdog servicing remain responsive.
  for (size_t budget = 0; budget < 64 && DEBUG_SERIAL.available(); ++budget) {
    const char c = static_cast<char>(DEBUG_SERIAL.read());
    if (c == '\r') continue;
    if (c == '\n') {
      if (overflow) DEBUG_SERIAL.println("{\"usb_config\":\"error\",\"reason\":\"line_too_long\"}");
      else if (used) { line[used] = '\0'; command(); }
      used = 0;
      overflow = false;
    } else if (!overflow) {
      if (used < sizeof(line) - 1) line[used++] = c;
      else overflow = true;
    }
  }
}

int deviceId() { return static_cast<int>(active.id); }
IPAddress deviceIP() { return IPAddress(active.ip); }
void deviceMac(uint8_t* mac) { memcpy(mac, ethernetMac, sizeof(ethernetMac)); }
