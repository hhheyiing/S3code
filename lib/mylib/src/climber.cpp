#include <climber.h>

#include <relay.h>
#include <serial_ports.h>

#include <stdio.h>
#include <string.h>

namespace {
constexpr size_t RECEIVE_BUFFER_SIZE = 192;
constexpr uint32_t CHECK_INTERVAL_MS = 1000;
constexpr uint32_t RESPONSE_TIMEOUT_MS = 5000;
constexpr uint32_t OFFLINE_PROBE_INTERVAL_MS = 10000;

enum class LinkState : uint8_t {
  STARTING,
  ONLINE,
  OFFLINE
};

char receiveBuffer[RECEIVE_BUFFER_SIZE] = {};
size_t receiveIndex = 0;
ClimberStatus currentStatus = {0.0f, 0.0f, 0.0f, 0.0f, 0, 1000, false, 0, "unknown"};
portMUX_TYPE statusMux = portMUX_INITIALIZER_UNLOCKED;
SemaphoreHandle_t transmitMutex = nullptr;
LinkState linkState = LinkState::STARTING;
uint32_t startupTimeMs = 0;
uint32_t lastCheckTimeMs = 0;
uint32_t lastResponseTimeMs = 0;

bool sendCommand(const char* command) {
  if (command == nullptr || transmitMutex == nullptr) {
    return false;
  }
  if (xSemaphoreTake(transmitMutex, pdMS_TO_TICKS(20)) != pdTRUE) {
    return false;
  }
  CLIMBER_SERIAL.print(command);
  CLIMBER_SERIAL.print("\r\n");
  xSemaphoreGive(transmitMutex);
  return true;
}

void markResponseReceived(uint32_t now) {
  lastResponseTimeMs = now;
  linkState = LinkState::ONLINE;
  portENTER_CRITICAL(&statusMux);
  currentStatus.connected = true;
  currentStatus.responseAgeMs = 0;
  portEXIT_CRITICAL(&statusMux);
}

bool parseStatusLine(const char* line) {
  ClimberStatus parsed = {};
  char fault[CLIMBER_FAULT_LENGTH] = {};
  const int fields = sscanf(
      line,
      "voltage=%fV current=%fA target_power=%fW actual_power=%fW PWM=%d/%d fault=%31s",
      &parsed.voltage,
      &parsed.current,
      &parsed.targetPower,
      &parsed.actualPower,
      &parsed.pwm,
      &parsed.pwmMax,
      fault);
  if (fields != 7) {
    return false;
  }

  parsed.connected = true;
  parsed.responseAgeMs = 0;
  strlcpy(parsed.fault, fault, sizeof(parsed.fault));

  portENTER_CRITICAL(&statusMux);
  currentStatus = parsed;
  portEXIT_CRITICAL(&statusMux);
  markResponseReceived(millis());
  return true;
}

bool parseFaultLine(const char* line) {
  char fault[CLIMBER_FAULT_LENGTH] = {};
  if (sscanf(line, "FAULT=%31s", fault) != 1) {
    return false;
  }

  portENTER_CRITICAL(&statusMux);
  strlcpy(currentStatus.fault, fault, sizeof(currentStatus.fault));
  portEXIT_CRITICAL(&statusMux);
  markResponseReceived(millis());
  return true;
}

void processLine(char* line) {
  while (*line == ' ' || *line == '\t') {
    ++line;
  }
  if (*line == '\0') {
    return;
  }
  if (!parseStatusLine(line)) {
    parseFaultLine(line);
  }
}

void updateConnectionAndChecks() {
  const uint32_t now = millis();

  if (linkState == LinkState::ONLINE &&
      now - lastResponseTimeMs >= RESPONSE_TIMEOUT_MS) {
    linkState = LinkState::OFFLINE;
    portENTER_CRITICAL(&statusMux);
    currentStatus.connected = false;
    portEXIT_CRITICAL(&statusMux);
  } else if (linkState == LinkState::STARTING &&
             now - startupTimeMs >= RESPONSE_TIMEOUT_MS) {
    linkState = LinkState::OFFLINE;
  }

  uint32_t interval = CHECK_INTERVAL_MS;
  if (linkState == LinkState::OFFLINE) {
    interval = OFFLINE_PROBE_INTERVAL_MS;
    if (relayIsActive()) {
      return;
    }
  }

  if (now - lastCheckTimeMs >= interval) {
    requestClimberCheck();
  }
}
}  // namespace

void climber_setup() {
  CLIMBER_SERIAL.begin(
      CLIMBER_BAUD_RATE, SERIAL_8N1, CLIMBER_RX_PIN, CLIMBER_TX_PIN);
  transmitMutex = xSemaphoreCreateMutex();
  startupTimeMs = millis();
  lastCheckTimeMs = startupTimeMs - CHECK_INTERVAL_MS;
  requestClimberCheck();
}

void loop_read() {
  while (CLIMBER_SERIAL.available() > 0) {
    const char character = static_cast<char>(CLIMBER_SERIAL.read());
    if (character == '\n') {
      receiveBuffer[receiveIndex] = '\0';
      if (receiveIndex > 0 && receiveBuffer[receiveIndex - 1] == '\r') {
        receiveBuffer[receiveIndex - 1] = '\0';
      }
      processLine(receiveBuffer);
      receiveIndex = 0;
    } else if (receiveIndex < RECEIVE_BUFFER_SIZE - 1) {
      receiveBuffer[receiveIndex++] = character;
    } else {
      receiveIndex = 0;
    }
  }

  updateConnectionAndChecks();
}

void setspeed(int speed) {
  speed = constrain(speed, -100, 100);
  char command[24];
  snprintf(command, sizeof(command), "setspeed %d", speed);
  sendCommand(command);
}

void setpower(int powerPercent) {
  powerPercent = constrain(powerPercent, -100, 100);
  char command[24];
  snprintf(command, sizeof(command), "setpower %d", powerPercent);
  sendCommand(command);
}

void unlockClimber() {
  sendCommand("unlock");
}

void requestClimberCheck() {
  if (sendCommand("check")) {
    lastCheckTimeMs = millis();
  }
}

void stopClimberSerial() {
  setspeed(0);
}

ClimberStatus getClimberStatus() {
  const uint32_t now = millis();
  ClimberStatus result;
  portENTER_CRITICAL(&statusMux);
  result = currentStatus;
  portEXIT_CRITICAL(&statusMux);

  if (linkState == LinkState::STARTING) {
    result.responseAgeMs = now - startupTimeMs;
  } else {
    result.responseAgeMs = now - lastResponseTimeMs;
  }
  result.connected = linkState == LinkState::ONLINE &&
                     result.responseAgeMs < RESPONSE_TIMEOUT_MS;
  return result;
}
