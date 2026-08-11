#include <SPI.h>
#include <Ethernet.h>
#include <esp_task_wdt.h>
#include <TCP.h>
#include <serial_ports.h>

#if defined(DEVICE_PROFILE_LEFT) || defined(LEFT)
byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
IPAddress w_staticIP(192, 168, 1, 100);
#endif

#if defined(DEVICE_PROFILE_RIGHT) || defined(RIGHT)
byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xEC};
IPAddress w_staticIP(192, 168, 1, 101);
#endif

#if defined(DEVICE_PROFILE_TEXT) || defined(text)
byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xEC};
IPAddress w_staticIP(192, 168, 1, 101);
#endif

IPAddress w_serverIP(192, 168, 1, 121);
const int w_serverPort = 8888;
IPAddress w_gateway(192, 168, 1, 1);
IPAddress w_subnet(255, 255, 255, 0);

#define W5500_BUFFER_SIZE 256
char jsonBuffer[W5500_BUFFER_SIZE];
size_t W5500_bufferIndex = 0;

#define MY_CS 39
#define MY_SCK 38
#define MY_MOSI 40
#define MY_MISO 41
#define MY_RST 42

EthernetClient client;
unsigned long lastHeartbeat_w5500 = 0;

namespace {
constexpr unsigned long W5500_RECONNECT_INTERVAL_MS = 2000;

enum class W5500State : uint8_t {
  WAIT_LINK,
  WAIT_TCP_RETRY,
  TCP_CONNECTING,
  TCP_CONNECTED
};

W5500State w5500State = W5500State::WAIT_LINK;
unsigned long lastConnectAttempt = 0;

void resetW5500CommandBuffer() {
  W5500_bufferIndex = 0;
  jsonBuffer[0] = '\0';
}

void enterWaitLink() {
  if (w5500State != W5500State::WAIT_LINK) {
    DEBUG_SERIAL.println("[W5500] link off");
  }

  client.stop();
  resetW5500CommandBuffer();
  w5500State = W5500State::WAIT_LINK;
}

void enterTcpRetry(unsigned long now) {
  client.stop();
  resetW5500CommandBuffer();
  lastConnectAttempt = now;
  w5500State = W5500State::WAIT_TCP_RETRY;
}

void logLinkOn() {
  DEBUG_SERIAL.print("[W5500] link on ip=");
  DEBUG_SERIAL.println(Ethernet.localIP());
}

void connectTcp(unsigned long now) {
  DEBUG_SERIAL.print("[W5500] TCP connecting server=");
  DEBUG_SERIAL.print(w_serverIP);
  DEBUG_SERIAL.print(":");
  DEBUG_SERIAL.println(w_serverPort);

  lastConnectAttempt = now;
  if (!client.connect(w_serverIP, w_serverPort)) {
    DEBUG_SERIAL.println("[W5500] TCP connect failed");
    client.stop();
    w5500State = W5500State::WAIT_TCP_RETRY;
    return;
  }

  DEBUG_SERIAL.print("[W5500] TCP connected server=");
  DEBUG_SERIAL.print(w_serverIP);
  DEBUG_SERIAL.print(":");
  DEBUG_SERIAL.println(w_serverPort);

  client.setTimeout(20);
  sendPCBClimberRegistration(client);
  lastHeartbeat_w5500 = now;
  w5500State = W5500State::TCP_CONNECTED;
}
}  // namespace

void W5500_setup() {
  pinMode(MY_RST, OUTPUT);
  digitalWrite(MY_RST, HIGH);
  esp_task_wdt_reset();

  SPI.begin(MY_SCK, MY_MISO, MY_MOSI, MY_CS);
  Ethernet.init(MY_CS);
  esp_task_wdt_reset();

  Ethernet.begin(mac, w_staticIP, w_gateway, w_subnet);
  resetW5500CommandBuffer();
  w5500State = W5500State::WAIT_LINK;
}

void W5500_loop() {
  const unsigned long now = millis();
  const bool linkIsUp = Ethernet.linkStatus() != LinkOFF;

  switch (w5500State) {
    case W5500State::WAIT_LINK:
      if (linkIsUp) {
        logLinkOn();
        // Make the first connection attempt eligible on the next loop.
        lastConnectAttempt = now - W5500_RECONNECT_INTERVAL_MS;
        w5500State = W5500State::WAIT_TCP_RETRY;
      }
      break;

    case W5500State::WAIT_TCP_RETRY:
      if (!linkIsUp) {
        enterWaitLink();
      } else if (now - lastConnectAttempt >= W5500_RECONNECT_INTERVAL_MS) {
        w5500State = W5500State::TCP_CONNECTING;
      }
      break;

    case W5500State::TCP_CONNECTING:
      if (!linkIsUp) {
        enterWaitLink();
      } else {
        connectTcp(now);
      }
      break;

    case W5500State::TCP_CONNECTED:
      if (!linkIsUp) {
        enterWaitLink();
      } else if (!client.connected()) {
        DEBUG_SERIAL.println("[W5500] TCP disconnected");
        enterTcpRetry(now);
      } else {
        readNetworkCommands(
            client,
            NetworkSource::W5500,
            jsonBuffer,
            W5500_BUFFER_SIZE,
            W5500_bufferIndex);
        sendPCBClimberStatus(client, lastHeartbeat_w5500);
      }
      break;
  }
}
