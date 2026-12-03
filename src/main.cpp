#include <Arduino.h>
#include <ArduinoJson.h>
#include <control_command.h>
#include <web_portal.h>
#include <device_config.h>
#include <WiFi.h>
#include <climber.h>
#include <encoder.h>
#include <ganzi485.h>
#include <network_queue.h>
#include <relay.h>
#include <serial_ports.h>
#include <servo.h>
#include <TCP.h>
#include <w5500.h>
#include "esp_task_wdt.h"

namespace {
constexpr UBaseType_t MAIN_TASK_PRIORITY = 4;
constexpr UBaseType_t WORKER_TASK_PRIORITY = 3;
constexpr UBaseType_t NETWORK_TASK_PRIORITY = 2;
constexpr uint32_t WORKER_TASK_STACK_SIZE = 4096;
constexpr uint32_t NETWORK_TASK_STACK_SIZE = 6144;
constexpr BaseType_t WORKER_TASK_CORE = 1;
constexpr BaseType_t NETWORK_TASK_CORE = 0;
constexpr size_t MAX_COMMANDS_PER_LOOP = 4;

TaskHandle_t wifiTaskHandle = nullptr;
TaskHandle_t w5500TaskHandle = nullptr;
TaskHandle_t climberReadTaskHandle = nullptr;
TaskHandle_t ganzi485TaskHandle = nullptr;
TaskHandle_t encoderTaskHandle = nullptr;
bool ganzi485Ready = false;
bool provisioned = false;

void setupWatchdog() {
  ESP_ERROR_CHECK(esp_task_wdt_init(5, true));
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
}

void wifiNetworkTask(void* parameter) {
  (void)parameter;
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    loop_TCP();
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void w5500NetworkTask(void* parameter) {
  (void)parameter;
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    W5500_loop();
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void climberReadTask(void* parameter) {
  (void)parameter;
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    loop_read();
    const ClimberStatus status = getClimberStatus();
    updateNetworkClimberStatus(
        status.pwm,
        status.pwmMax,
        status.voltage,
        status.current,
        status.targetPower,
        status.actualPower,
        status.connected,
        status.responseAgeMs,
        status.fault);
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void ganzi485Task(void* parameter) {
  (void)parameter;
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    ganzi485_loop();
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void encoderProcessingTask(void* parameter) {
  (void)parameter;
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    encoder_loop();
    updateNetworkEncoderStatus(printCount, printSpeed);
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

bool startWorkerTasks() {
  bool success = true;

  BaseType_t result = xTaskCreatePinnedToCore(
      climberReadTask,
      "ClimberRead",
      WORKER_TASK_STACK_SIZE,
      nullptr,
      WORKER_TASK_PRIORITY,
      &climberReadTaskHandle,
      WORKER_TASK_CORE);
  if (result != pdPASS) {
    climberReadTaskHandle = nullptr;
    success = false;
  }

  if (ganzi485Ready) {
    result = xTaskCreatePinnedToCore(
        ganzi485Task,
        "Ganzi485",
        WORKER_TASK_STACK_SIZE,
        nullptr,
        WORKER_TASK_PRIORITY,
        &ganzi485TaskHandle,
        WORKER_TASK_CORE);
    if (result != pdPASS) {
      ganzi485TaskHandle = nullptr;
      success = false;
    }
  } else {
    success = false;
  }

  result = xTaskCreatePinnedToCore(
      encoderProcessingTask,
      "EncoderProcess",
      WORKER_TASK_STACK_SIZE,
      nullptr,
      WORKER_TASK_PRIORITY,
      &encoderTaskHandle,
      WORKER_TASK_CORE);
  if (result != pdPASS) {
    encoderTaskHandle = nullptr;
    success = false;
  }

  return success;
}

bool startNetworkTasks() {
  BaseType_t result = xTaskCreatePinnedToCore(
      wifiNetworkTask,
      "WifiNetwork",
      NETWORK_TASK_STACK_SIZE,
      nullptr,
      NETWORK_TASK_PRIORITY,
      &wifiTaskHandle,
      NETWORK_TASK_CORE);
  if (result != pdPASS) {
    return false;
  }

  result = xTaskCreatePinnedToCore(
      w5500NetworkTask,
      "W5500Network",
      NETWORK_TASK_STACK_SIZE,
      nullptr,
      NETWORK_TASK_PRIORITY,
      &w5500TaskHandle,
      NETWORK_TASK_CORE);
  if (result != pdPASS) {
    // Keep the independently running WiFi task and its watchdog subscription.
    return false;
  }

  return true;
}

void stopSelectedActuators(uint8_t mask) {
  if (mask & 1) { Climber_off(); stopClimberSerial(); }
  if (ganzi485Ready) {
    if (mask & 2) sendMoveCommand(GANZI1_SERIAL, -1);
    if (mask & 4) sendMoveCommand(GANZI2_SERIAL, -1);
  }
}

void processQueuedNetworkCommands() {
  NetworkCommandMessage message;
  size_t processed = 0;

  while (processed < MAX_COMMANDS_PER_LOOP &&
         receiveNetworkCommand(message, 0)) {
    if (deviceRestartPending()) break;
    stopSelectedActuators(takeControlStops());
    JsonDocument command;
    if (!deserializeJson(command, message.json) &&
        acceptControlCommand(message, commandMotionMask(command))) processJsonCommand(message.json);
    ++processed;
  }
}

void updateActuatorNetworkStatus() {
  updateNetworkActuatorStatus(static_cast<uint8_t>(currentClimberState));
}
}  // namespace

void setup() {
  setupWatchdog();
  vTaskPrioritySet(nullptr, MAIN_TASK_PRIORITY);

  DEBUG_SERIAL.begin(DEBUG_BAUD_RATE);
  provisioned = deviceConfigBegin();
  relay_setup();
  if (!webPortalBegin()) DEBUG_SERIAL.println("[Web] startup failed");
  if (!provisioned) {
    W5500_setup();
    DEBUG_SERIAL.println("[Config] ARP provisioning pool .200-.219; actuators disabled");
    return;
  }
  TCP_setup();
  DEBUG_SERIAL.printf(
      "[Memory] flash=%u psram=%u free_psram=%u\n",
      ESP.getFlashChipSize(),
      ESP.getPsramSize(),
      ESP.getFreePsram());
  climber_setup();
  W5500_setup();
  ganzi485Ready = ganzi485_setup();
  if (ganzi485Ready) {
    sendMoveCommand(GANZI485_SERIAL, 0);
  } else {
    DEBUG_SERIAL.println("[RTOS] ganzi485 setup failed");
  }
  esp_task_wdt_reset();
  encoder_setup();
  esp_task_wdt_reset();

  if (!networkQueueBegin()) {
    DEBUG_SERIAL.println("[RTOS] command queue creation failed");
    return;
  }

  updateActuatorNetworkStatus();
  const ClimberStatus climberStatus = getClimberStatus();
  updateNetworkClimberStatus(
      climberStatus.pwm,
      climberStatus.pwmMax,
      climberStatus.voltage,
      climberStatus.current,
      climberStatus.targetPower,
      climberStatus.actualPower,
      climberStatus.connected,
      climberStatus.responseAgeMs,
      climberStatus.fault);
  updateNetworkEncoderStatus(printCount, printSpeed);

  if (!startWorkerTasks()) {
    DEBUG_SERIAL.println("[RTOS] worker task creation failed; restarting");
    ESP.restart();
  }

  if (!startNetworkTasks()) {
    DEBUG_SERIAL.println("[RTOS] network task creation failed");
  }

  setControlReady(true);

  // servo_setup() remains opt-in because it immediately triggers servo actions.
}

void loop() {
  deviceConfigLoop();
  if (deviceRestartPending() || webOtaMaintenance()) {
    static bool stopSent = false;
    if (provisioned && !stopSent) {
      Climber_off();
      stopClimberSerial();
      if (ganzi485Ready) {
        sendMoveCommand(GANZI1_SERIAL, -1);
        sendMoveCommand(GANZI2_SERIAL, -1);
      }
      stopSent = true;
    }
    if (webOtaMaintenance()) webOtaStopped();
    // Configuration mode owns W5500 here; keep responses flowing before reboot.
    if (!provisioned) W5500_loop();
    if (deviceRestartDue()) ESP.restart();
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
    return;
  }
  if (!provisioned) {
    W5500_loop();
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
    return;
  }
  stopSelectedActuators(takeControlStops());
  processQueuedNetworkCommands();
  checkTimeouts();
  updateActuatorNetworkStatus();
  esp_task_wdt_reset();
  vTaskDelay(pdMS_TO_TICKS(1));
}
