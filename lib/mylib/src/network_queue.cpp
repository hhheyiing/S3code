#include <network_queue.h>

#include <string.h>
#include <mutex>
#include <control_policy.h>

namespace {
QueueHandle_t commandQueue = nullptr;
std::mutex commandMutex;
ControlPolicy policy;
bool ready = false;
NetworkLinkSnapshot links = {};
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

bool enqueueNetworkCommand(NetworkSource source, const char* json, uint32_t session) {
  std::lock_guard<std::mutex> lock(commandMutex);
  if (commandQueue == nullptr || json == nullptr) {
    return false;
  }

  const size_t length = strnlen(json, NETWORK_COMMAND_CAPACITY);
  if (length == 0 || length >= NETWORK_COMMAND_CAPACITY) {
    return false;
  }

  NetworkCommandMessage message = {};
  message.source = source;
  message.sequence = ++policy.ticket;
  message.session = session;
  message.created = millis();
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

void registerWebSession(size_t slot, uint32_t session) {
  std::lock_guard<std::mutex> lock(commandMutex);
  if (slot >= 4) return;
  const uint32_t old = policy.sessions[slot].id;
  for (int i=0; i<3; ++i) if (old && policy.owners[i].session == old) policy.stop(1<<i);
  policy.sessions[slot].id = session;
  policy.sessions[slot].heartbeat = millis();
}
void heartbeatWebSession(uint32_t session) {
  std::lock_guard<std::mutex> lock(commandMutex); policy.heartbeat(session, millis());
}
void requestControlStop(uint8_t mask) {
  std::lock_guard<std::mutex> lock(commandMutex); policy.stop(mask);
}
uint8_t takeControlStops() {
  std::lock_guard<std::mutex> lock(commandMutex); return policy.takeStops(millis());
}
bool acceptControlCommand(const NetworkCommandMessage& message, uint8_t mask) {
  std::lock_guard<std::mutex> lock(commandMutex);
  return policy.accept(message.sequence, mask, message.session, message.created, millis());
}
void setControlReady(bool value) { std::lock_guard<std::mutex> lock(commandMutex); ready=value; }
bool controlReady() { std::lock_guard<std::mutex> lock(commandMutex); return ready; }
void updateWifiLink(bool tcp) { std::lock_guard<std::mutex> lock(commandMutex); links.wifiTcp=tcp; }
void updateEthernetLinks(bool link, bool tcp, bool management) {
  std::lock_guard<std::mutex> lock(commandMutex); links.ethernetLink=link; links.ethernetTcp=tcp; links.managementTcp=management;
}
NetworkLinkSnapshot getNetworkLinkSnapshot() { std::lock_guard<std::mutex> lock(commandMutex); return links; }
