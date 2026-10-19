#pragma once
#include <Arduino.h>
#include <vector>
class Preferences {
 public:
  inline static std::vector<uint8_t> blob;
  inline static bool failWrite=false;
  bool begin(const char*, bool) { return true; }
  size_t getBytesLength(const char*) { return blob.size(); }
  size_t getBytes(const char*, void* p, size_t n) { if(blob.size()!=n)return 0; memcpy(p,blob.data(),n); return n; }
  size_t putBytes(const char*, const void* p, size_t n) {
    if(failWrite)return 0;
    auto b=static_cast<const uint8_t*>(p); blob.assign(b,b+n); return n;
  }
};
