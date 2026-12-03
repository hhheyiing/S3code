#include <ganzi485.h>

#include <network_queue.h>
#include <serial_ports.h>

#include <math.h>

namespace {
constexpr uint8_t FRAME_HEADER = 0xAA;
constexpr uint8_t FRAME_END = 0xFF;
constexpr uint8_t COMMAND_POSITION_REPORT = 0x01;
constexpr uint8_t COMMAND_ERROR_CODE = 0x09;
constexpr size_t MAX_FRAME_SIZE = 16;
constexpr unsigned long AUTO_QUERY_INTERVAL_MS = 300;
constexpr unsigned long QUERY_RESPONSE_TIMEOUT_MS = 80;
constexpr uint8_t MAX_CONSECUTIVE_POSITION_TIMEOUTS = 3;
constexpr float POSITION_TOLERANCE_CM = 3.0f;

enum class AutoQueryState : uint8_t {
  IDLE,
  WAIT_POSITION,
  WAIT_ERROR_CODE
};

class GanziController {
 public:
  HardwareSerial& serialPort;
  size_t index;
  int rxPin;
  int txPin;
  GanziController(HardwareSerial& port, size_t channel, int rx, int tx)
      : serialPort(port), index(channel), rxPin(rx), txPin(tx) {}

  SemaphoreHandle_t ganziSerialMutex = nullptr;
  portMUX_TYPE targetMux = portMUX_INITIALIZER_UNLOCKED;
  uint8_t receiveFrame[MAX_FRAME_SIZE] = {};
  size_t receiveIndex = 0;
  size_t expectedFrameSize = 0;
  AutoQueryState autoQueryState = AutoQueryState::IDLE;
  unsigned long lastAutoQueryStart = 0;
  unsigned long querySentAt = 0;
  bool positionResponseReceived = false;
  bool errorCodeResponseReceived = false;
  uint8_t consecutivePositionTimeouts = 0;
  bool targetActive = false;
  bool targetReached = false;
  int targetDistanceCm = 0;

  bool isAsciiDigit(uint8_t value) {
    return value >= '0' && value <= '9';
  }

  void resetReceiveFrame() {
    receiveIndex = 0;
    expectedFrameSize = 0;
  }

  void handlePositionFrame(const uint8_t* frame, size_t frameSize) {
    if (frameSize != 9 || frame[2] != COMMAND_POSITION_REPORT ||
        !isAsciiDigit(frame[3]) || !isAsciiDigit(frame[4]) ||
        !isAsciiDigit(frame[5]) || frame[6] != '.' ||
        !isAsciiDigit(frame[7])) {
      return;
    }

    const float distanceCm =
        static_cast<float>((frame[3] - '0') * 100 +
                           (frame[4] - '0') * 10 +
                           (frame[5] - '0')) +
        static_cast<float>(frame[7] - '0') / 10.0f;

    updateNetworkGanziDistance(index, distanceCm, true);
    updateNetworkGanziConnection(index, true);
    consecutivePositionTimeouts = 0;
    positionResponseReceived = true;

    portENTER_CRITICAL(&targetMux);
    // Latch completion until a new target; feedback drift must not restart motion.
    if (targetActive && !targetReached) {
      targetReached =
          fabsf(distanceCm - static_cast<float>(targetDistanceCm)) <=
          POSITION_TOLERANCE_CM;
    }
    portEXIT_CRITICAL(&targetMux);

    DEBUG_SERIAL.printf("[Ganzi%u] position=%.1f cm\n", static_cast<unsigned>(index + 1), distanceCm);
  }

  void handleErrorCodeFrame(const uint8_t* frame, size_t frameSize) {
    if (frameSize != 5 || frame[2] != COMMAND_ERROR_CODE) {
      return;
    }

    updateNetworkGanziErrorCode(index, frame[3], true);
    errorCodeResponseReceived = true;
    DEBUG_SERIAL.printf("[Ganzi%u] error_code=%u\n", static_cast<unsigned>(index + 1), frame[3]);
  }

  void consumeReceivedByte(uint8_t value) {
    if (receiveIndex == 0 && value != FRAME_HEADER) {
      return;
    }

    receiveFrame[receiveIndex++] = value;

    if (receiveIndex == 2) {
      expectedFrameSize = static_cast<size_t>(receiveFrame[1]) + 2;
      if (expectedFrameSize < 5 || expectedFrameSize > MAX_FRAME_SIZE) {
        resetReceiveFrame();
        return;
      }
    }

    if (expectedFrameSize == 0 || receiveIndex < expectedFrameSize) {
      return;
    }

    if (receiveFrame[expectedFrameSize - 1] == FRAME_END) {
      if (receiveFrame[2] == COMMAND_POSITION_REPORT) {
        handlePositionFrame(receiveFrame, expectedFrameSize);
      } else if (receiveFrame[2] == COMMAND_ERROR_CODE) {
        handleErrorCodeFrame(receiveFrame, expectedFrameSize);
      }
    }
    resetReceiveFrame();
  }

  bool writeSerialPacket(
      HardwareSerial& serialPort, const uint8_t* packet, size_t packetSize) {
    if (ganziSerialMutex == nullptr ||
        xSemaphoreTakeRecursive(ganziSerialMutex, pdMS_TO_TICKS(20)) != pdTRUE) {
      DEBUG_SERIAL.println("[Ganzi485] serial busy");
      return false;
    }

    serialPort.write(packet, packetSize);
    serialPort.flush();
    xSemaphoreGiveRecursive(ganziSerialMutex);
    return true;
  }

  bool sendTargetDistancePacket(HardwareSerial& serialPort, int distanceCm) {
    const uint8_t packet[] = {
        0xAA,
        0x07,
        0x80,
        static_cast<uint8_t>((distanceCm / 100) + '0'),
        static_cast<uint8_t>(((distanceCm / 10) % 10) + '0'),
        static_cast<uint8_t>((distanceCm % 10) + '0'),
        '.',
        '0',
        0xFF};
    return writeSerialPacket(serialPort, packet, sizeof(packet));
  }

  void retryTargetIfNeeded() {
    bool shouldRetry = false;
    int distanceCm = 0;

    portENTER_CRITICAL(&targetMux);
    shouldRetry = targetActive && !targetReached;
    distanceCm = targetDistanceCm;
    portEXIT_CRITICAL(&targetMux);

    if (shouldRetry) {
      sendTargetDistancePacket(serialPort, distanceCm);
    }
  }

  bool setup() {
    if (ganziSerialMutex == nullptr) {
      ganziSerialMutex = xSemaphoreCreateRecursiveMutex();
      if (ganziSerialMutex == nullptr) {
        return false;
      }
    }

    serialPort.begin(
        GANZI485_BAUD_RATE, SERIAL_8N1, rxPin, txPin);
    resetReceiveFrame();
    updateNetworkGanziConnection(index, false);
    updateNetworkGanziDistance(index, 0.0f, false);
    updateNetworkGanziErrorCode(index, 0, false);
    autoQueryState = AutoQueryState::IDLE;
    consecutivePositionTimeouts = 0;
    portENTER_CRITICAL(&targetMux);
    targetActive = false;
    targetReached = false;
    targetDistanceCm = 0;
    portEXIT_CRITICAL(&targetMux);
    lastAutoQueryStart = millis() - AUTO_QUERY_INTERVAL_MS;
    return true;
  }

  void move(int distanceCm) {
    if (ganziSerialMutex == nullptr ||
        xSemaphoreTakeRecursive(ganziSerialMutex, pdMS_TO_TICKS(20)) != pdTRUE) return;
    moveLocked(distanceCm);
    xSemaphoreGiveRecursive(ganziSerialMutex);
  }

  void moveLocked(int distanceCm) {
    if (distanceCm < 0) {
      const uint8_t stopCommand[] = {0xAA, 0x03, 0x04, 0x00, 0xFF};
      const uint8_t resetCommand[] = {0xAA, 0x03, 0x08, 0x00, 0xFF};
      const uint8_t queryPositionCommand[] = {0xAA, 0x03, 0x01, 0x00, 0xFF};
      const uint8_t queryErrorCodeCommand[] = {0xAA, 0x03, 0x09, 0x00, 0xFF};

      if (distanceCm == -1 || distanceCm == -2) {
        portENTER_CRITICAL(&targetMux);
        targetActive = false;
        targetReached = false;
        portEXIT_CRITICAL(&targetMux);
      }

      if (distanceCm == -1) {
        writeSerialPacket(serialPort, stopCommand, sizeof(stopCommand));
      } else if (distanceCm == -2) {
        writeSerialPacket(serialPort, resetCommand, sizeof(resetCommand));
      } else if (distanceCm == -3) {
        writeSerialPacket(
            serialPort, queryPositionCommand, sizeof(queryPositionCommand));
      } else if (distanceCm == -4) {
        writeSerialPacket(
            serialPort, queryErrorCodeCommand, sizeof(queryErrorCodeCommand));
      }
      return;
    }

    if (distanceCm > 50) {
      distanceCm = 50;
    }

    portENTER_CRITICAL(&targetMux);
    targetDistanceCm = distanceCm;
    targetActive = true;
    targetReached = false;
    portEXIT_CRITICAL(&targetMux);

    sendTargetDistancePacket(serialPort, distanceCm);
  }

  void loop() {
    if (ganziSerialMutex == nullptr ||
        xSemaphoreTakeRecursive(ganziSerialMutex, 0) != pdTRUE) {
      return;
    }

    while (serialPort.available() > 0) {
      consumeReceivedByte(static_cast<uint8_t>(serialPort.read()));
    }

    const unsigned long now = millis();
    switch (autoQueryState) {
      case AutoQueryState::IDLE:
        if (now - lastAutoQueryStart >= AUTO_QUERY_INTERVAL_MS) {
          positionResponseReceived = false;
          lastAutoQueryStart = now;
          querySentAt = now;
          moveLocked(-3);
          autoQueryState = AutoQueryState::WAIT_POSITION;
        }
        break;

      case AutoQueryState::WAIT_POSITION:
        if (positionResponseReceived) {
          errorCodeResponseReceived = false;
          updateNetworkGanziErrorCode(index, 0, false);
          querySentAt = now;
          moveLocked(-4);
          autoQueryState = AutoQueryState::WAIT_ERROR_CODE;
        } else if (now - querySentAt >= QUERY_RESPONSE_TIMEOUT_MS) {
          if (consecutivePositionTimeouts <
              MAX_CONSECUTIVE_POSITION_TIMEOUTS) {
            ++consecutivePositionTimeouts;
          }
          if (consecutivePositionTimeouts >=
              MAX_CONSECUTIVE_POSITION_TIMEOUTS) {
            updateNetworkGanziConnection(index, false);
          }
          retryTargetIfNeeded();
          autoQueryState = AutoQueryState::IDLE;
        }
        break;

      case AutoQueryState::WAIT_ERROR_CODE:
        if (errorCodeResponseReceived ||
            now - querySentAt >= QUERY_RESPONSE_TIMEOUT_MS) {
          if (!errorCodeResponseReceived) {
            updateNetworkGanziErrorCode(index, 0, false);
          }
          retryTargetIfNeeded();
          autoQueryState = AutoQueryState::IDLE;
        }
        break;
    }
    xSemaphoreGiveRecursive(ganziSerialMutex);
  }
};

GanziController controllers[] = {
    {GANZI1_SERIAL, 0, GANZI1_RX_PIN, GANZI1_TX_PIN},
    {GANZI2_SERIAL, 1, GANZI485_RX_PIN, GANZI485_TX_PIN}};
}  // namespace

bool ganzi485_setup() {
  bool ready = true;
  for (auto& controller : controllers) {
    if (!controller.setup()) ready = false;
  }
  return ready;
}

void sendMoveCommand(HardwareSerial& serialPort, int distanceCm) {
  for (auto& controller : controllers) {
    if (&controller.serialPort == &serialPort) {
      controller.move(distanceCm);
      return;
    }
  }
}

void ganzi485_loop() {
  for (auto& controller : controllers) controller.loop();
}
