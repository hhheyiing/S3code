#include <cassert>
#include <iostream>
#include "../../lib/mylib/src/device_config.cpp"
void send(const std::string& s) {
  Serial.output.clear();
  for(char c:s) Serial.input.push_back(c);
  while(Serial.available()) deviceConfigLoop();
}
void reboot() { active={}; saved={}; configured=false; used=0; overflow=false; }
int main() {
  assert(!deviceConfigBegin());
  send("{\"usb_config\":\"set\",\"id\":7,\"ip\":\"192.168.1.107\"}\r\n");
  assert(saved.id==7 && deviceId()==0);
  assert(Serial.output.find("manual_restart")!=std::string::npos);
  reboot(); assert(deviceConfigBegin());
  assert(deviceId()==7 && deviceIP().toString()=="192.168.1.107");
  for (auto ip : {"192.168.1.0","192.168.1.1","192.168.1.119","192.168.1.121","192.168.1.255","192.168.2.10","192.168.1.256","192.168.1.10x","192.168.1","192.168.1.10.2"}) {
    send(std::string("{\"usb_config\":\"set\",\"id\":8,\"ip\":\"")+ip+"\"}\n");
    assert(saved.id==7);
  }
  for(auto id : {"0","-1","65536","1.5","true","null","\"8\""}) {
    send(std::string("{\"usb_config\":\"set\",\"id\":")+id+",\"ip\":\"192.168.1.108\"}\n");
    assert(saved.id==7);
  }
  Preferences::failWrite=true;
  send("{\"usb_config\":\"set\",\"id\":8,\"ip\":\"192.168.1.108\"}\n");
  assert(saved.id==7 && Serial.output.find("save_failed")!=std::string::npos);
  Preferences::failWrite=false;
  send(std::string(220,'x')+"\n{\"usb_config\":\"get\"}\n");
  assert(Serial.output.find("line_too_long")!=std::string::npos);
  assert(Serial.output.find("active_id")!=std::string::npos);
  send("{\"usb_config\":\"set\",\"id\":65535,\"ip\":\"192.168.1.254\"}\n");
  assert(saved.id==65535 && deviceId()==7);
  reboot(); assert(deviceConfigBegin() && deviceId()==65535);
  Preferences::blob[0]=99; reboot(); assert(!deviceConfigBegin());
  std::cout << "PASS: commissioning, save/load, deferred apply, validation, storage failure and USB overflow recovery\n";
}
