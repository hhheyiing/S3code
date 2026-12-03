#include <relay.h>

#include <ArduinoJson.h>
#include <climber.h>
#include <device_config.h>
#include <ganzi485.h>
#include <network_queue.h>
#include <serial_ports.h>

#include <string.h>

namespace {
constexpr int CLIMBER_UP_PIN = 6;
constexpr int CLIMBER_DOWN_PIN = 7;
constexpr int LED_PIN = 48;

uint32_t lastControlTimeMs = 0;
bool relayActive = false;
bool serialMotionActive = false;

void setSerialState(int value) {
  Climber_off();
  if (value > 0) {
    currentClimberState = STATE_CLIMBER_UP;
    serialMotionActive = true;
  } else if (value < 0) {
    currentClimberState = STATE_CLIMBER_DOWN;
    serialMotionActive = true;
  } else {
    currentClimberState = STATE_STOPPED;
    serialMotionActive = false;
  }
  lastControlTimeMs = millis();
}

bool readCommandValue(JsonDocument& doc, int& value) {
  if (!doc["value"].is<int>()) {
    return false;
  }
  value = doc["value"].as<int>();
  return value >= -100 && value <= 100;
}

void processNamedCommand(JsonDocument& doc) {
  if (!doc["climber_cmd"].is<const char*>()) {
    return;
  }

  const char* command = doc["climber_cmd"];
  int value = 0;
  if (strcmp(command, "setspeed") == 0 && readCommandValue(doc, value)) {
    setSerialState(value);
    updateNetworkClimberCommand(value, 0);
    setspeed(value);
  } else if (strcmp(command, "setpower") == 0 &&
             readCommandValue(doc, value)) {
    setSerialState(value);
    updateNetworkClimberCommand(0, value);
    setpower(value);
  } else if (strcmp(command, "unlock") == 0) {
    unlockClimber();
  } else if (strcmp(command, "check") == 0) {
    requestClimberCheck();
  } else if (strcmp(command, "relay_up") == 0) {
    Climber_up();
  } else if (strcmp(command, "relay_down") == 0) {
    Climber_down();
  } else if (strcmp(command, "relay_stop") == 0) {
    Climber_off();
  }
}
}  // namespace

DeviceState currentClimberState = STATE_STOPPED;

void relay_setup() {
  digitalWrite(CLIMBER_UP_PIN, LOW);
  digitalWrite(CLIMBER_DOWN_PIN, LOW);
  pinMode(CLIMBER_UP_PIN, OUTPUT);
  pinMode(CLIMBER_DOWN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  LED_off();
  updateNetworkClimberCommand(0, 0);
}

void LED_on() {
  digitalWrite(LED_PIN, HIGH);
}

void LED_off() {
  digitalWrite(LED_PIN, LOW);
}

void Climber_up() {
  // Always release the opposite relay before closing the requested relay.
  digitalWrite(CLIMBER_DOWN_PIN, LOW);
  digitalWrite(CLIMBER_UP_PIN, HIGH);
  relayActive = true;
  serialMotionActive = false;
  updateNetworkClimberCommand(0, 0);
  currentClimberState = STATE_CLIMBER_UP;
  lastControlTimeMs = millis();
}

void Climber_down() {
  digitalWrite(CLIMBER_UP_PIN, LOW);
  digitalWrite(CLIMBER_DOWN_PIN, HIGH);
  relayActive = true;
  serialMotionActive = false;
  updateNetworkClimberCommand(0, 0);
  currentClimberState = STATE_CLIMBER_DOWN;
  lastControlTimeMs = millis();
}

void Climber_off() {
  digitalWrite(CLIMBER_UP_PIN, LOW);
  digitalWrite(CLIMBER_DOWN_PIN, LOW);
  relayActive = false;
  updateNetworkClimberCommand(0, 0);
  currentClimberState = STATE_STOPPED;
}

bool relayIsActive() {
  return relayActive;
}

void checkTimeouts() {
  if (relayActive && millis() - lastControlTimeMs >= deviceClimberStopTimeoutMs()) {
    Climber_off();
  }

  if (serialMotionActive &&
      millis() - lastControlTimeMs >= deviceClimberStopTimeoutMs()) {
    serialMotionActive = false;
    currentClimberState = STATE_STOPPED;
    updateNetworkClimberCommand(0, 0);
    stopClimberSerial();
  }
}

void processJsonCommand(const char* jsonStr) {
  JsonDocument doc;
  if (deserializeJson(doc, jsonStr)) {
    return;
  }

  processNamedCommand(doc);

  if (doc["LED"].is<const char*>()) {
    const char* value = doc["LED"];
    if (strcmp(value, "on") == 0) {
      LED_on();
    } else if (strcmp(value, "off") == 0) {
      LED_off();
    }
  }

  if (doc["Climber"].is<const char*>()) {
    const char* value = doc["Climber"];
    if (strcmp(value, "up") == 0) {
      Climber_up();
    } else if (strcmp(value, "down") == 0) {
      Climber_down();
    } else if (strcmp(value, "stop") == 0) {
      Climber_off();
    }
  }

  if (doc["relay"].is<const char*>()) {
    const char* value = doc["relay"];
    if (strcmp(value, "up") == 0) {
      Climber_up();
    } else if (strcmp(value, "down") == 0) {
      Climber_down();
    } else if (strcmp(value, "stop") == 0) {
      Climber_off();
    }
  }

  if (doc["setspeed"].is<int>()) {
    const int speed = doc["setspeed"].as<int>();
    if (speed >= -100 && speed <= 100) {
      setSerialState(speed);
      updateNetworkClimberCommand(speed, 0);
      setspeed(speed);
    }
  }

  if (doc["setpower"].is<int>()) {
    const int power = doc["setpower"].as<int>();
    if (power >= -100 && power <= 100) {
      setSerialState(power);
      updateNetworkClimberCommand(0, power);
      setpower(power);
    }
  }

  if (doc["unlock"].is<bool>() && doc["unlock"].as<bool>()) {
    unlockClimber();
  }

  if (doc["check"].is<bool>() && doc["check"].as<bool>()) {
    requestClimberCheck();
  }

  // Explicit per-actuator fields override legacy commands for that actuator.
  // Even an invalid explicit value suppresses fallback to prevent unintended motion.
  for (int ganziId = 1; ganziId <= 2; ++ganziId) {
    const char* key = ganziId == 1 ? "ganzi1_distance" : "ganzi2_distance";
    JsonVariantConst value = doc[key];
    if (value.isUnbound()) {
      const JsonVariantConst selector = doc["ganzi_id"];
      const bool selected = selector.isUnbound()
          ? ganziId == 2
          : selector.is<int>() && selector.as<int>() == ganziId;
      if (!selected) continue;
      value = doc["ganzi_distance"];
    }
    if (value.is<int>()) {
      sendMoveCommand(
          ganziId == 1 ? GANZI1_SERIAL : GANZI2_SERIAL, value.as<int>());
    }
  }
}
