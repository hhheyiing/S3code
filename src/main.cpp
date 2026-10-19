#include <Arduino.h>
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
  esp_task_wdt_init(5, true);
  esp_task_wdt_add(nullptr);
}

void wifiNetworkTask(void* parameter) {
  (void)parameter;
  for (;;) {
    loop_TCP();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void w5500NetworkTask(void* parameter) {
  (void)parameter;
  for (;;) {
    W5500_loop();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void climberReadTask(void* parameter) {
  (void)parameter;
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
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void ganzi485Task(void* parameter) {
  (void)parameter;
  for (;;) {
    ganzi485_loop();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void encoderProcessingTask(void* parameter) {
  (void)parameter;
  for (;;) {
    encoder_loop();
    updateNetworkEncoderStatus(printCount, printSpeed);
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
    vTaskDelete(wifiTaskHandle);
    wifiTaskHandle = nullptr;
    return false;
  }

  return true;
}

void processQueuedNetworkCommands() {
  NetworkCommandMessage message;
  size_t processed = 0;

  while (processed < MAX_COMMANDS_PER_LOOP &&
         receiveNetworkCommand(message, 0)) {
    processJsonCommand(message.json);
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
  if (!provisioned) {
    DEBUG_SERIAL.println("[Config] USB provisioning required; networking and actuators disabled");
    return;
  }
  TCP_setup();
  DEBUG_SERIAL.printf(
      "[Memory] flash=%u psram=%u free_psram=%u\n",
      ESP.getFlashChipSize(),
      ESP.getPsramSize(),
      ESP.getFreePsram());
  relay_setup();
  climber_setup();
  W5500_setup();
  ganzi485Ready = ganzi485_setup();
  if (ganzi485Ready) {
    sendMoveCommand(GANZI485_SERIAL, 0);
  } else {
    DEBUG_SERIAL.println("[RTOS] ganzi485 setup failed");
  }
  encoder_setup();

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
    DEBUG_SERIAL.println("[RTOS] worker task creation failed; using loop fallback");
  }

  if (!startNetworkTasks()) {
    DEBUG_SERIAL.println("[RTOS] network task creation failed");
  }

  // servo_setup() remains opt-in because it immediately triggers servo actions.
}

void loop() {
  deviceConfigLoop();
  if (!provisioned) {
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1));
    return;
  }
  processQueuedNetworkCommands();
  checkTimeouts();
  updateActuatorNetworkStatus();
  esp_task_wdt_reset();
  vTaskDelay(pdMS_TO_TICKS(1));
}
