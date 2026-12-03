#include <cassert>
#include <iostream>
#include <network_queue.h>
static GanziStatusSnapshot snapshots[2] = {};
void updateNetworkGanziConnection(size_t i, bool connected) {
  snapshots[i].connected = connected;
  if (!connected) { snapshots[i].distanceValid=false; snapshots[i].errorCodeValid=false; }
}
void updateNetworkGanziDistance(size_t i, float distance, bool valid) {
  snapshots[i].distance=distance; snapshots[i].distanceValid=valid;
}
void updateNetworkGanziErrorCode(size_t i, uint8_t code, bool valid) {
  snapshots[i].errorCode=code; snapshots[i].errorCodeValid=valid;
}
#include "../../lib/mylib/src/ganzi485.cpp"
int main() {
  assert(ganzi485_setup());
  assert(Serial0.tx==43 && Serial0.rx==44 && Serial0.baud==38400);
  assert(Serial2.tx==15 && Serial2.rx==16 && Serial2.baud==38400);
  assert(Serial0.packets.empty() && Serial2.packets.empty());
  sendMoveCommand(Serial0,20);
  assert(Serial2.packets.empty());
  assert((Serial0.packets.back()==std::vector<uint8_t>{0xAA,7,0x80,'0','2','0','.','0',0xFF}));
  sendMoveCommand(Serial2,35);
  sendMoveCommand(Serial0,-1);
  assert(!controllers[0].targetActive && controllers[1].targetActive);
  auto n=Serial0.packets.size();
  controllers[0].retryTargetIfNeeded();
  assert(Serial0.packets.size()==n);
  controllers[1].retryTargetIfNeeded();
  assert(Serial2.packets.back()[5]=='5');
  sendMoveCommand(Serial0,80);
  assert(controllers[0].targetDistanceCm==50);
  sendMoveCommand(Serial0,-2);
  assert(!controllers[0].targetActive && controllers[1].targetActive);
  Serial0.input={0xAA,7,1,'0','1'};
  Serial2.input={0xAA,7,1,'0','3','5','.','0',0xFF};
  ganzi485_loop();
  assert(!snapshots[0].connected && snapshots[1].connected);
  assert(snapshots[1].distance==35 && controllers[1].targetReached);
  Serial0.input={'2','.','0',0xFF};
  ganzi485_loop();
  assert(snapshots[0].distance==12 && snapshots[0].connected);
  Serial0.input={0xAA,3,9,2,0xFF};
  Serial2.input={0xAA,3,9,1,0xFF};
  ganzi485_loop();
  assert(snapshots[0].errorCode==2 && snapshots[1].errorCode==1);
  for (int i=0;i<3;++i) {
    controllers[0].autoQueryState=AutoQueryState::WAIT_POSITION;
    controllers[0].positionResponseReceived=false;
    controllers[0].querySentAt=clockMs;
    clockMs+=81;
    controllers[0].loop();
  }
  assert(!snapshots[0].connected && snapshots[1].connected);
  assert(!snapshots[0].distanceValid && snapshots[1].distance==35);
  sendMoveCommand(Serial0,20);
  const uint8_t outside[] = {0xAA,7,1,'0','1','6','.','9',0xFF};
  const uint8_t boundary[] = {0xAA,7,1,'0','1','7','.','0',0xFF};
  controllers[0].handlePositionFrame(outside, sizeof(outside));
  assert(!controllers[0].targetReached);
  controllers[0].handlePositionFrame(boundary, sizeof(boundary));
  assert(controllers[0].targetReached);
  controllers[0].handlePositionFrame(outside, sizeof(outside));
  assert(controllers[0].targetReached);
  n=Serial0.packets.size();
  controllers[0].retryTargetIfNeeded();
  assert(Serial0.packets.size()==n);
  sendMoveCommand(Serial0,25);
  assert(!controllers[0].targetReached);
  const uint8_t upper[] = {0xAA,7,1,'0','2','8','.','0',0xFF};
  controllers[0].handlePositionFrame(upper, sizeof(upper));
  assert(controllers[0].targetReached);
  std::cout << "PASS: UART pins, routing, frame isolation, independent targets, stop/reset, clamp, status, timeout isolation, 3cm tolerance and completion latch\n";
}
