#ifndef CLIMBER_H
#define CLIMBER_H

#include <Arduino.h>

constexpr size_t CLIMBER_FAULT_LENGTH = 32;

struct ClimberStatus {
  float voltage;
  float current;
  float targetPower;
  float actualPower;
  int pwm;
  int pwmMax;
  bool connected;
  uint32_t responseAgeMs;
  char fault[CLIMBER_FAULT_LENGTH];
};

void climber_setup();
void loop_read();
void setspeed(int speed);
void setpower(int powerPercent);
void unlockClimber();
void requestClimberCheck();
void stopClimberSerial();
ClimberStatus getClimberStatus();

#endif
