#pragma once
#include <Arduino.h>
struct IPAddress {
  uint8_t bytes[4];
  IPAddress(const uint8_t* p) { memcpy(bytes,p,4); }
  std::string toString() const { return std::to_string(bytes[0])+"."+std::to_string(bytes[1])+"."+std::to_string(bytes[2])+"."+std::to_string(bytes[3]); }
};
