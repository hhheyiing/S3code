#ifndef SERIAL_PORTS_H
#define SERIAL_PORTS_H

#include <Arduino.h>

#define DEBUG_SERIAL Serial
#define CLIMBER_SERIAL Serial1
#define GANZI1_SERIAL Serial0
#define GANZI2_SERIAL Serial2
#define GANZI485_SERIAL GANZI2_SERIAL

constexpr uint32_t DEBUG_BAUD_RATE = 115200;

constexpr uint32_t CLIMBER_BAUD_RATE = 115200;
constexpr int CLIMBER_RX_PIN = 18;
constexpr int CLIMBER_TX_PIN = 17;

constexpr int GANZI1_RX_PIN = 44;
constexpr int GANZI1_TX_PIN = 43;

constexpr uint32_t GANZI485_BAUD_RATE = 38400;
constexpr int GANZI485_RX_PIN = 16;
constexpr int GANZI485_TX_PIN = 15;

#endif
