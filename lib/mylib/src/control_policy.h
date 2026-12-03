#pragma once
#include <stdint.h>
#include <stddef.h>
// Pure policy, accessed under the queue mutex on ESP32; independently host-tested.
struct ControlPolicy {
  struct Owner { uint32_t session = 0; } owners[3];
  struct Session { uint32_t id = 0, heartbeat = 0; } sessions[4];
  uint32_t ticket = 0, cutoff[3] = {};
  uint8_t pending = 0;
  void heartbeat(uint32_t id, uint32_t now) {
    for (auto& s : sessions) if (s.id == id) { s.heartbeat = now; return; }
  }
  bool alive(uint32_t id, uint32_t now) const {
    for (auto& s : sessions) if (s.id == id) return uint32_t(now - s.heartbeat) < 2000;
    return false;
  }
  void stop(uint8_t mask) {
    pending |= mask;
    for (int i=0; i<3; ++i) if (mask & (1<<i)) { cutoff[i] = ticket; owners[i].session = 0; }
  }
  uint8_t takeStops(uint32_t now) {
    for (int i=0; i<3; ++i) if (owners[i].session && !alive(owners[i].session, now)) stop(1<<i);
    uint8_t mask = pending; pending = 0; return mask;
  }
  bool accept(uint32_t serial, uint8_t mask, uint32_t session, uint32_t created, uint32_t now) {
    if (session && (!alive(session,now) || uint32_t(now-created) >= 2000)) return false;
    for (int i=0;i<3;++i) if ((mask & (1<<i)) && int32_t(serial-cutoff[i]) <= 0) return false;
    for (int i=0;i<3;++i) if (mask & (1<<i)) owners[i].session=session;
    return true;
  }
};
