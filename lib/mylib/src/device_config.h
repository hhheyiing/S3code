#pragma once
#include <Arduino.h>
#include <IPAddress.h>

bool deviceConfigBegin();
void deviceConfigLoop();
int deviceId();
IPAddress deviceIP();
void deviceMac(uint8_t* mac);
