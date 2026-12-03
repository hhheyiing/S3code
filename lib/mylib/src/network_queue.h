#ifndef NETWORK_QUEUE_H
#define NETWORK_QUEUE_H

#include <Arduino.h>

constexpr size_t NETWORK_COMMAND_CAPACITY = 256;
constexpr UBaseType_t NETWORK_COMMAND_QUEUE_LENGTH = 12;

enum class NetworkSource : uint8_t {
  WIFI = 0,
  W5500 = 1,
  W5500_MANAGEMENT = 2,
  WEB = 3
};

struct NetworkCommandMessage {
  NetworkSource source;
  uint32_t sequence;
  uint32_t session;
  uint32_t created;
  uint16_t length;
  char json[NETWORK_COMMAND_CAPACITY];
};

constexpr size_t GANZI_COUNT = 2;
struct GanziStatusSnapshot {
  bool connected;
  float distance;
  bool distanceValid;
  uint8_t errorCode;
  bool errorCodeValid;
};

struct NetworkStatusSnapshot {
  int pwm;
  int pwmMax;
  int commandSpeed;
  int commandPower;
  float voltage;
  float current;
  float targetPower;
  float actualPower;
  bool climberConnected;
  uint32_t climberResponseAgeMs;
  char climberFault[32];
  int64_t pulseCount;
  int64_t pulseSpeed;
  GanziStatusSnapshot ganzi[GANZI_COUNT];
  uint8_t climberState;
};

bool networkQueueBegin();
bool enqueueNetworkCommand(NetworkSource source, const char* json, uint32_t session = 0);
bool receiveNetworkCommand(NetworkCommandMessage& message, TickType_t waitTicks);
void updateNetworkActuatorStatus(uint8_t climberState);
void updateNetworkClimberCommand(int speed, int power);
void updateNetworkClimberStatus(
    int pwm,
    int pwmMax,
    float voltage,
    float current,
    float targetPower,
    float actualPower,
    bool connected,
    uint32_t responseAgeMs,
    const char* fault);
void updateNetworkEncoderStatus(int64_t pulseCount, int64_t pulseSpeed);
void updateNetworkGanziConnection(size_t index, bool connected);
void updateNetworkGanziDistance(size_t index, float distanceCm, bool valid);
void updateNetworkGanziErrorCode(size_t index, uint8_t errorCode, bool valid);
NetworkStatusSnapshot getNetworkStatusSnapshot();


void registerWebSession(size_t slot, uint32_t session);
void heartbeatWebSession(uint32_t session);
void requestControlStop(uint8_t mask);
uint8_t takeControlStops();
bool acceptControlCommand(const NetworkCommandMessage& message, uint8_t mask);
void setControlReady(bool ready);
bool controlReady();
struct NetworkLinkSnapshot { bool wifiTcp, ethernetLink, ethernetTcp, managementTcp; };
void updateWifiLink(bool tcp);
void updateEthernetLinks(bool link, bool tcp, bool management);
NetworkLinkSnapshot getNetworkLinkSnapshot();

#endif
