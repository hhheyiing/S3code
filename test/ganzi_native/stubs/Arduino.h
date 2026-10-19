#pragma once
#include <cstdint>
#include <cstddef>
#include <deque>
#include <vector>
using UBaseType_t = unsigned;
using TickType_t = unsigned;
using SemaphoreHandle_t = int*;
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)0)
#define portEXIT_CRITICAL(x) ((void)0)
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
#define SERIAL_8N1 0
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { static int m; return &m; }
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t, unsigned) { return 1; }
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t) {}
inline unsigned long clockMs = 0;
inline unsigned long millis() { return clockMs; }
struct HardwareSerial {
  int rx = -1, tx = -1;
  unsigned baud = 0;
  std::deque<uint8_t> input;
  std::vector<std::vector<uint8_t>> packets;
  void begin(unsigned b, int, int r, int t) { baud=b; rx=r; tx=t; }
  int available() { return static_cast<int>(input.size()); }
  int read() { int b=input.front(); input.pop_front(); return b; }
  void write(const uint8_t* p, size_t n) { packets.emplace_back(p,p+n); }
  void flush() {}
  void println(const char*) {}
  template<typename... T> void printf(const char*, T...) {}
};
inline HardwareSerial Serial, Serial0, Serial1, Serial2;
