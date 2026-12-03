#include <cassert>
#include <iostream>
#include "../../lib/mylib/src/device_config.cpp"
void send(const std::string& s) {
  Serial.output.clear();
  for(char c:s) Serial.input.push_back(c);
  while(Serial.available()) deviceConfigLoop();
}
void reboot() { active=Config(); saved=Config(); configured=false; used=0; overflow=false; restartPending=false; }
int main() {
  assert(!deviceConfigBegin());
  send("{\"usb_config\":\"set\",\"id\":7,\"ip\":\"192.168.1.107\"}\r\n");
  assert(saved.id==7 && deviceId()==0);
  assert(deviceRestartPending() && !deviceRestartDue());
  fakeTime += 1999; assert(!deviceRestartDue());
  fakeTime += 1; assert(deviceRestartDue());
  assert(Serial.output.find("auto_restart")!=std::string::npos);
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
  send("{\"usb_config\":\"set\",\"server_ip\":\"192.168.1.120\"}\n");
  assert(saved.id==65535 && IPAddress(saved.serverIP).toString()=="192.168.1.120");
  assert(deviceServerIP().toString()=="192.168.1.121");
  reboot(); assert(deviceConfigBegin());
  assert(deviceServerIP().toString()=="192.168.1.120");
  send("{\"usb_config\":\"set\",\"server_ip\":\"192.168.1.119\"}\n");
  assert(IPAddress(saved.serverIP).toString()=="192.168.1.120");
  send("{\"usb_config\":\"set\",\"server_ip\":\"192.168.1.254\"}\n");
  assert(IPAddress(saved.serverIP).toString()=="192.168.1.120");
  LegacyConfig legacy = {1, 9, {192,168,1,109}};
  preferences.putBytes("config", &legacy, sizeof(legacy));
  reboot(); assert(deviceConfigBegin() && deviceId()==9);
  assert(deviceServerIP().toString()=="192.168.1.121");
  String reply;
  assert(handleDeviceConfigCommand(R"({"device_config":"set","id":12,"ip":"192.168.1.112","server_ip":"192.168.1.120"})", false, reply));
  assert(reply.find("forbidden")!=std::string::npos && saved.id==9);
  assert(handleDeviceConfigCommand(R"({"device_config":"set","id":12,"ip":"192.168.1.112","server_ip":"192.168.1.120"})", true, reply));
  assert(saved.id==12 && deviceId()==9 && reply.find("saved")!=std::string::npos);
  assert(deviceRestartPending() && !deviceRestartDue());
  assert(handleDeviceConfigCommand(R"({"device_config":"get"})", true, reply));
  assert(reply.find("saved_server_ip")!=std::string::npos);
  assert(!handleDeviceConfigCommand(R"({"setspeed":0})", true, reply));
  reboot(); assert(deviceConfigBegin() && deviceId()==12);

  ConfigV2 v2 = {}; v2.version=2;v2.id=15;v2.ip[0]=192;v2.ip[1]=168;v2.ip[2]=1;v2.ip[3]=115;v2.serverIP[3]=120;
  preferences.putBytes("config",&v2,sizeof(v2));reboot();assert(deviceConfigBegin());
  assert(deviceId()==15 && deviceServerIP().toString()=="192.168.1.120");
  assert(deviceWifiSsid()=="NanoAP120");
  auto result=deviceSaveConfig(R"({"device_config":"set","wifi_ssid":"SiteNet","wifi_password":"password123","wifi_server_ip":"10.2.3.4"})");
  assert(result.find("saved")!=std::string::npos && saved.version==4);
  assert(deviceWifiSsid()=="NanoAP120");
  reboot();assert(deviceConfigBegin());assert(deviceWifiSsid()=="SiteNet" && deviceWifiPassword()=="password123" && deviceWifiServerIP().toString()=="10.2.3.4");
  result=deviceManagementReport();assert(result.find("password123")==std::string::npos && result.find("wifi_password")==std::string::npos);
  deviceSaveConfig(R"({"device_config":"set","wifi_password":""})");assert(std::string(saved.wifiPassword)=="password123");
  for(auto value : {"0.0.0.0","127.0.0.1","224.1.1.1","255.255.255.255","1.2.3.999","10.2.3.4x"}){
    result=deviceSaveConfig((std::string("{\"device_config\":\"set\",\"wifi_server_ip\":\"")+value+"\"}").c_str());
    assert(result.find("error")!=std::string::npos);
  }
  result=deviceSaveConfig(R"({"device_config":"set","wifi_password":"short"})");assert(result.find("error")!=std::string::npos);
  result=deviceSaveConfig(R"({"device_config":"set","wifi_ssid":""})");assert(result.find("error")!=std::string::npos);
  Preferences::failWrite=true;deviceSaveConfig(R"({"device_config":"set","wifi_ssid":"Lost"})");assert(std::string(saved.wifiSsid)=="SiteNet");Preferences::failWrite=false;
  reboot();assert(deviceConfigBegin());deviceScheduleRestart();assert(deviceRestartPending());fakeTime+=2000;assert(deviceRestartDue());
  ConfigV3 v3 = {}; v3.version=3;v3.id=15;v3.ip[0]=192;v3.ip[1]=168;v3.ip[2]=1;v3.ip[3]=115;
  preferences.putBytes("config",&v3,sizeof(v3));reboot();assert(deviceConfigBegin());
  assert(deviceClimberStopTimeoutMs()==5000);
  for(auto value : {"0","301","-1","1.5","true","null","\"10\""}) {
    result=deviceSaveConfig((std::string("{\"device_config\":\"set\",\"climber_stop_seconds\":")+value+"}").c_str());
    assert(result.find("invalid_climber_stop_seconds")!=std::string::npos);
    assert(saved.climberStopSeconds==5);
  }
  for(auto seconds : {1,300,12}) {
    result=deviceSaveConfig((std::string("{\"device_config\":\"set\",\"climber_stop_seconds\":")+std::to_string(seconds)+"}").c_str());
    assert(result.find("saved")!=std::string::npos);
    reboot();assert(deviceConfigBegin());assert(deviceClimberStopTimeoutMs()==seconds*1000U);
  }
  Preferences::blob[0]=99; reboot(); assert(!deviceConfigBegin());
  std::cout << "PASS: commissioning, save/load, deferred apply, validation, storage failure and USB overflow recovery\n";
}
