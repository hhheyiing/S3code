#include <device_config.h>
#include <provision_address.h>
#include <SPI.h>
#include <Ethernet.h>
#include <esp_task_wdt.h>
#include <TCP.h>
#include <serial_ports.h>

const int w_serverPort = 8888;
IPAddress w_gateway(192, 168, 1, 1);
IPAddress w_subnet(255, 255, 255, 0);

#define W5500_BUFFER_SIZE 256

#define MY_CS 39
#define MY_SCK 38
#define MY_MOSI 40
#define MY_MISO 41
#define MY_RST 42

EthernetClient client;

namespace {
constexpr unsigned long W5500_RECONNECT_INTERVAL_MS = 2000;

enum class W5500State : uint8_t {
  WAIT_LINK,
  WAIT_TCP_RETRY,
  TCP_CONNECTING,
  TCP_CONNECTED
};

struct ServerConnection {
  EthernetClient& client;
  IPAddress ip;
  W5500State state = W5500State::WAIT_LINK;
  unsigned long lastConnectAttempt = 0;
  unsigned long lastHeartbeat = 0;
  char buffer[W5500_BUFFER_SIZE] = {};
  size_t bufferIndex = 0;

  ServerConnection(EthernetClient& socket, IPAddress address)
      : client(socket), ip(address) {}
};

EthernetClient secondClient;
ServerConnection servers[] = {
    {client, IPAddress(192, 168, 1, 121)},
    {secondClient, IPAddress(192, 168, 1, 119)}};
constexpr size_t SERVER_COUNT = sizeof(servers) / sizeof(servers[0]);
size_t firstServer = 0;

void resetW5500CommandBuffer(ServerConnection& server) {
  server.bufferIndex = 0;
  server.buffer[0] = '\0';
}

void enterWaitLink(ServerConnection& server) {
  server.client.stop();
  resetW5500CommandBuffer(server);
  server.state = W5500State::WAIT_LINK;
}

void enterTcpRetry(ServerConnection& server, unsigned long now) {
  server.client.stop();
  resetW5500CommandBuffer(server);
  server.lastConnectAttempt = now;
  server.state = W5500State::WAIT_TCP_RETRY;
}

void logLinkOn() {
  DEBUG_SERIAL.print("[W5500] link on ip=");
  DEBUG_SERIAL.println(Ethernet.localIP());
}

void connectTcp(ServerConnection& server) {
  DEBUG_SERIAL.print("[W5500] TCP connecting server=");
  DEBUG_SERIAL.print(server.ip);
  DEBUG_SERIAL.print(":");
  DEBUG_SERIAL.println(w_serverPort);

  server.lastConnectAttempt = millis();
  if (!server.client.connect(server.ip, w_serverPort)) {
    DEBUG_SERIAL.println("[W5500] TCP connect failed");
    server.client.stop();
    server.state = W5500State::WAIT_TCP_RETRY;
    return;
  }

  DEBUG_SERIAL.print("[W5500] TCP connected server=");
  DEBUG_SERIAL.print(server.ip);
  DEBUG_SERIAL.print(":");
  DEBUG_SERIAL.println(w_serverPort);

  server.client.setTimeout(20);
  if (deviceIsConfigured()) sendPCBClimberRegistration(server.client);
  else server.client.println(deviceManagementReport());
  server.lastHeartbeat = millis();
  server.state = W5500State::TCP_CONNECTED;
}
}  // namespace

void W5500_setup() {
  pinMode(MY_RST, OUTPUT);
  digitalWrite(MY_RST, HIGH);
  esp_task_wdt_reset();

  SPI.begin(MY_SCK, MY_MISO, MY_MOSI, MY_CS);
  Ethernet.init(MY_CS);
  esp_task_wdt_reset();

  byte mac[6];
  deviceMac(mac);
  servers[0].ip = deviceServerIP();
  Ethernet.begin(mac, deviceIP(), w_gateway, w_gateway, w_subnet);
  // Bound hardware retries and the blocking TCP connection attempt.
  Ethernet.setRetransmissionTimeout(100);
  Ethernet.setRetransmissionCount(2);
  for (auto& server : servers) {
    server.client.setConnectionTimeout(300);
    resetW5500CommandBuffer(server);
    server.state = W5500State::WAIT_LINK;
  }
  firstServer = 0;
}

void W5500_loop() {
  updateEthernetLinks(Ethernet.linkStatus() == LinkON,
      servers[0].state == W5500State::TCP_CONNECTED,
      servers[1].state == W5500State::TCP_CONNECTED);

  if (!deviceIsConfigured()) {
    if (!provisionAddressLoop()) {
      if (servers[1].state != W5500State::WAIT_LINK) enterWaitLink(servers[1]);
      return;
    }
  }
  const unsigned long now = millis();
  const bool linkIsUp = Ethernet.linkStatus() != LinkOFF;

  // Rotate service order; process established sockets before reconnecting.
  for (size_t offset = 0; offset < SERVER_COUNT; ++offset) {
    auto& server = servers[(firstServer + offset) % SERVER_COUNT];
    if (!deviceIsConfigured() && &server == &servers[0]) continue;
    switch (server.state) {
      case W5500State::WAIT_LINK:
        if (linkIsUp) {
          logLinkOn();
          // Make the first connection attempt eligible on the next loop.
          server.lastConnectAttempt = now - W5500_RECONNECT_INTERVAL_MS;
          server.state = W5500State::WAIT_TCP_RETRY;
        }
        break;

      case W5500State::WAIT_TCP_RETRY:
        if (!linkIsUp) {
          enterWaitLink(server);
        } else if (now - server.lastConnectAttempt >= W5500_RECONNECT_INTERVAL_MS) {
          server.state = W5500State::TCP_CONNECTING;
        }
        break;

      case W5500State::TCP_CONNECTING:
        if (!linkIsUp) {
          enterWaitLink(server);
        }
        break;

      case W5500State::TCP_CONNECTED:
        if (!linkIsUp) {
          enterWaitLink(server);
        } else if (!server.client.connected()) {
          DEBUG_SERIAL.println("[W5500] TCP disconnected");
          enterTcpRetry(server, now);
        } else {
          readNetworkCommands(
              server.client,
              &server == &servers[1] ? NetworkSource::W5500_MANAGEMENT : NetworkSource::W5500,
              server.buffer,
              W5500_BUFFER_SIZE,
              server.bufferIndex);
          if (deviceIsConfigured()) sendPCBClimberStatus(server.client, server.lastHeartbeat);
          else if (millis()-server.lastHeartbeat >= HEARTBEAT_INTERVAL) {
            server.client.println(deviceManagementReport());
            server.lastHeartbeat=millis();
          }
        }
        break;
    }
  }
  // At most one blocking connection attempt per loop.
  for (size_t offset = 0; offset < SERVER_COUNT; ++offset) {
    auto& server = servers[(firstServer + offset) % SERVER_COUNT];
    if (server.state == W5500State::TCP_CONNECTING) {
      connectTcp(server);
      break;
    }
  }
  firstServer = (firstServer + 1) % SERVER_COUNT;
}
