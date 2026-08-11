#ifndef NETWORK_QUEUE_H
#define NETWORK_QUEUE_H

#include <Arduino.h>

constexpr size_t NETWORK_COMMAND_CAPACITY = 256;
constexpr UBaseType_t NETWORK_COMMAND_QUEUE_LENGTH = 12;

enum class NetworkSource : uint8_t {
  WIFI = 0,
  W5500 = 1
};

struct NetworkCommandMessage {
  NetworkSource source;
  uint32_t sequence;
  uint16_t length;
  char json[NETWORK_COMMAND_CAPACITY];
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
  bool ganziConnected;
  float ganziDistance;
  bool ganziDistanceValid;
  uint8_t ganziErrorCode;
  bool ganziErrorCodeValid;
  uint8_t climberState;
};

bool networkQueueBegin();
bool enqueueNetworkCommand(NetworkSource source, const char* json);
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
void updateNetworkGanziConnection(bool connected);
void updateNetworkGanziDistance(float distanceCm, bool valid);
void updateNetworkGanziErrorCode(uint8_t errorCode, bool valid);
NetworkStatusSnapshot getNetworkStatusSnapshot();

#endif
