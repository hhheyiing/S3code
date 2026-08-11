#include <network_queue.h>

#include <string.h>

namespace {
QueueHandle_t commandQueue = nullptr;
uint32_t sourceSequences[2] = {0, 0};
portMUX_TYPE statusMux = portMUX_INITIALIZER_UNLOCKED;
NetworkStatusSnapshot statusSnapshot = {};
}  // namespace

bool networkQueueBegin() {
  if (commandQueue != nullptr) {
    return true;
  }

  commandQueue = xQueueCreate(
      NETWORK_COMMAND_QUEUE_LENGTH, sizeof(NetworkCommandMessage));
  return commandQueue != nullptr;
}

bool enqueueNetworkCommand(NetworkSource source, const char* json) {
  if (commandQueue == nullptr || json == nullptr) {
    return false;
  }

  const size_t length = strnlen(json, NETWORK_COMMAND_CAPACITY);
  if (length == 0 || length >= NETWORK_COMMAND_CAPACITY) {
    return false;
  }

  NetworkCommandMessage message = {};
  const size_t sourceIndex = static_cast<size_t>(source);
  message.source = source;
  message.sequence = ++sourceSequences[sourceIndex];
  message.length = static_cast<uint16_t>(length);
  memcpy(message.json, json, length);
  message.json[length] = '\0';

  return xQueueSend(commandQueue, &message, 0) == pdPASS;
}

bool receiveNetworkCommand(
    NetworkCommandMessage& message, TickType_t waitTicks) {
  if (commandQueue == nullptr) {
    return false;
  }
  return xQueueReceive(commandQueue, &message, waitTicks) == pdPASS;
}

void updateNetworkActuatorStatus(uint8_t climberState) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.climberState = climberState;
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkClimberCommand(int speed, int power) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.commandSpeed = speed;
  statusSnapshot.commandPower = power;
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkClimberStatus(
    int pwm,
    int pwmMax,
    float voltage,
    float current,
    float targetPower,
    float actualPower,
    bool connected,
    uint32_t responseAgeMs,
    const char* fault) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.pwm = pwm;
  statusSnapshot.pwmMax = pwmMax;
  statusSnapshot.voltage = voltage;
  statusSnapshot.current = current;
  statusSnapshot.targetPower = targetPower;
  statusSnapshot.actualPower = actualPower;
  statusSnapshot.climberConnected = connected;
  statusSnapshot.climberResponseAgeMs = responseAgeMs;
  strlcpy(
      statusSnapshot.climberFault,
      fault != nullptr ? fault : "unknown",
      sizeof(statusSnapshot.climberFault));
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkEncoderStatus(int64_t pulseCount, int64_t pulseSpeed) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.pulseCount = pulseCount;
  statusSnapshot.pulseSpeed = pulseSpeed;
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkGanziConnection(bool connected) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.ganziConnected = connected;
  if (!connected) {
    statusSnapshot.ganziDistance = 0.0f;
    statusSnapshot.ganziDistanceValid = false;
    statusSnapshot.ganziErrorCode = 0;
    statusSnapshot.ganziErrorCodeValid = false;
  }
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkGanziDistance(float distanceCm, bool valid) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.ganziDistance = distanceCm;
  statusSnapshot.ganziDistanceValid = valid;
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkGanziErrorCode(uint8_t errorCode, bool valid) {
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.ganziErrorCode = errorCode;
  statusSnapshot.ganziErrorCodeValid = valid;
  portEXIT_CRITICAL(&statusMux);
}

NetworkStatusSnapshot getNetworkStatusSnapshot() {
  NetworkStatusSnapshot result;
  portENTER_CRITICAL(&statusMux);
  result = statusSnapshot;
  portEXIT_CRITICAL(&statusMux);
  return result;
}
