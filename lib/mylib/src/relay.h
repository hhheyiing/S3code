#ifndef RELAY_H
#define RELAY_H

#include <Arduino.h>

enum DeviceState {
  STATE_STOPPED,
  STATE_CLIMBER_UP,
  STATE_CLIMBER_DOWN
};

extern DeviceState currentClimberState;

void relay_setup();
void LED_on();
void LED_off();
void Climber_up();
void Climber_down();
void Climber_off();
bool relayIsActive();
void checkTimeouts();
void processJsonCommand(const char* jsonStr);

#endif
