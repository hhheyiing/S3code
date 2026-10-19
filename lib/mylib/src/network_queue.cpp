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

void updateNetworkGanziConnection(size_t index, bool connected) {
  if (index >= GANZI_COUNT) return;
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.ganzi[index].connected = connected;
  if (!connected) {
    statusSnapshot.ganzi[index].distance = 0.0f;
    statusSnapshot.ganzi[index].distanceValid = false;
    statusSnapshot.ganzi[index].errorCode = 0;
    statusSnapshot.ganzi[index].errorCodeValid = false;
  }
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkGanziDistance(size_t index, float distanceCm, bool valid) {
  if (index >= GANZI_COUNT) return;
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.ganzi[index].distance = distanceCm;
  statusSnapshot.ganzi[index].distanceValid = valid;
  portEXIT_CRITICAL(&statusMux);
}

void updateNetworkGanziErrorCode(size_t index, uint8_t errorCode, bool valid) {
  if (index >= GANZI_COUNT) return;
  portENTER_CRITICAL(&statusMux);
  statusSnapshot.ganzi[index].errorCode = errorCode;
  statusSnapshot.ganzi[index].errorCodeValid = valid;
  portEXIT_CRITICAL(&statusMux);
}

NetworkStatusSnapshot getNetworkStatusSnapshot() {
  NetworkStatusSnapshot result;
  portENTER_CRITICAL(&statusMux);
  result = statusSnapshot;
  portEXIT_CRITICAL(&statusMux);
  return result;
}
