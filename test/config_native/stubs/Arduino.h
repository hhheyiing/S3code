#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <string>
#include <deque>
using String = std::string;
struct FakeSerial {
  std::deque<char> input;
  std::string output;
  int available() { return input.size(); }
  int read() { char c=input.front(); input.pop_front(); return c; }
  void print(const char*) {}
  void println(const char* s) { output+=std::string(s)+"\n"; }
  template<class T> void println(const T&) {}
  void println(const std::string& s) { output+=s+"\n"; }
};
inline FakeSerial Serial;

inline uint32_t fakeTime=0;
inline uint32_t millis(){return fakeTime;}
