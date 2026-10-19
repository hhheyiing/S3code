#include <cassert>
#include <iostream>
#include <utility>
#include <Arduino.h>
#define HIGH 1
#define LOW 0
#define OUTPUT 1
void digitalWrite(int, int) {}
void pinMode(int, int) {}
static int speed = 0;
void setspeed(int v) { speed = v; }
void setpower(int) {}
void unlockClimber() {}
void requestClimberCheck() {}
void stopClimberSerial() {}
void updateNetworkClimberCommand(int, int) {}
static std::vector<std::pair<int,int>> moves;
void sendMoveCommand(HardwareSerial& port, int distance) {
  moves.emplace_back(&port == &Serial0 ? 1 : 2, distance);
}
#include "../../lib/mylib/src/relay.cpp"
void expect(const char* json, std::vector<std::pair<int,int>> wanted) {
  moves.clear();
  processJsonCommand(json);
  assert(moves == wanted);
}
int main() {
  expect(R"({"setspeed":30,"ganzi1_distance":20,"ganzi2_distance":35})", {{1,20},{2,35}});
  assert(speed == 30);
  expect(R"({"climber_cmd":"setspeed","value":10,"ganzi1_distance":5})", {{1,5}});
  assert(speed == 10);
  expect(R"({"setspeed":0,"ganzi1_distance":-1,"ganzi2_distance":-1})", {{1,-1},{2,-1}});
  assert(speed == 0);
  expect(R"({"ganzi_id":1,"ganzi_distance":20})", {{1,20}});
  expect(R"({"ganzi_distance":35})", {{2,35}});
  expect(R"({"ganzi1_distance":5,"ganzi_id":1,"ganzi_distance":30})", {{1,5}});
  expect(R"({"ganzi1_distance":5,"ganzi_distance":30})", {{1,5},{2,30}});
  expect(R"({"ganzi1_distance":null,"ganzi_id":1,"ganzi_distance":30,"ganzi2_distance":8})", {{2,8}});
  expect(R"({"ganzi1_distance":"5","ganzi2_distance":8})", {{2,8}});
  expect(R"({"ganzi_id":3,"ganzi_distance":30,"ganzi1_distance":4})", {{1,4}});
  expect(R"({"ganzi_id":null,"ganzi_distance":30})", {});
  expect(R"({"ganzi1_distance":true,"ganzi2_distance":2.5})", {});
  expect("{}", {});
  expect("bad json", {});
  std::cout << "PASS: combined commands, stop, legacy, precedence and invalid fields\n";
}
