#ifndef GANZI485_H
#define GANZI485_H

#include <Arduino.h>

bool ganzi485_setup();
void ganzi485_loop();
void sendMoveCommand(HardwareSerial& serialPort, int distanceCm);

#endif
