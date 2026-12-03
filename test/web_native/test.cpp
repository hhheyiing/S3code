#include <cassert>
#include <iostream>
#include <control_command.h>
#include <ap_network.h>
#include <http_gate.h>
#include "../../lib/mylib/src/network_queue.cpp"
uint8_t mask(const char* text){JsonDocument d;assert(!deserializeJson(d,text));return commandMotionMask(d);}
bool web(const char* text,uint8_t expectedStop=0){JsonDocument in,out;assert(!deserializeJson(in,text));uint8_t stop=0;bool result=webCommand(in,out,stop);if(result)assert(stop==expectedStop);return result;}
int main(){
  assert(mask(R"({"setspeed":30,"ganzi1_distance":10,"ganzi2_distance":20})")==7);
  assert(mask(R"({"climber_cmd":"check","ganzi_id":1,"ganzi_distance":-3})")==0);
  assert(mask(R"({"setspeed":101,"ganzi1_distance":null,"ganzi_id":1,"ganzi_distance":10})")==0);
  assert(mask(R"({"ganzi_distance":20})")==4);
  assert(mask(R"({"ganzi1_distance":-1,"climber_cmd":"relay_up"})")==3);
  assert(web(R"({"target":"climber","action":"speed","value":-100})"));
  assert(web(R"({"target":"climber","action":"stop"})",1));
  assert(web(R"({"target":"ganzi2","action":"stop"})",4));
  assert(web(R"({"target":"ganzi1","action":"reset"})"));
  for(auto s:{R"({"target":"climber","action":"speed","value":101})",R"({"target":"ganzi1","action":"move","value":-1})",R"({"target":"ganzi2","action":"move","value":2.5})",R"({"target":"ganzi3","action":"move","value":1})",R"({"target":"climber","action":"unlock","extra":1})"})assert(!web(s));
  assert(networkQueueBegin());registerWebSession(0,100);registerWebSession(1,200);
  assert(enqueueNetworkCommand(NetworkSource::WEB,R"({"ganzi1_distance":10})",100));
  NetworkCommandMessage message;assert(receiveNetworkCommand(message,0));assert(acceptControlCommand(message,2));
  assert(enqueueNetworkCommand(NetworkSource::W5500,R"({"ganzi1_distance":20})"));assert(receiveNetworkCommand(message,0));assert(acceptControlCommand(message,2));
  assert(enqueueNetworkCommand(NetworkSource::WEB,R"({"ganzi2_distance":20})",200));assert(receiveNetworkCommand(message,0));assert(acceptControlCommand(message,4));
  clockMs=2000;assert(takeControlStops()==4); // server-owned actuator 1 keeps ownership
  heartbeatWebSession(100);
  assert(enqueueNetworkCommand(NetworkSource::WEB,R"({"setspeed":10})",100));assert(receiveNetworkCommand(message,0));assert(acceptControlCommand(message,1));
  clockMs=3500;heartbeatWebSession(100);assert(takeControlStops()==0);
  clockMs=5500;assert(takeControlStops()==1);
  for(unsigned i=0;i<NETWORK_COMMAND_QUEUE_LENGTH;++i)assert(enqueueNetworkCommand(NetworkSource::WIFI,R"({"setspeed":50})"));
  assert(!enqueueNetworkCommand(NetworkSource::WIFI,"{}"));requestControlStop(7);assert(takeControlStops()==7);
  while(receiveNetworkCommand(message,0))assert(!acceptControlCommand(message,1));
  assert(enqueueNetworkCommand(NetworkSource::WIFI,R"({"setspeed":20})"));assert(receiveNetworkCommand(message,0));assert(acceptControlCommand(message,1));
  heartbeatWebSession(100);assert(enqueueNetworkCommand(NetworkSource::WEB,R"({"ganzi1_distance":20})",100));assert(receiveNetworkCommand(message,0));clockMs+=2100;heartbeatWebSession(100);assert(!acceptControlCommand(message,2)); // stale queued motion cannot be revived
  assert(enqueueNetworkCommand(NetworkSource::WEB,R"({"ganzi1_distance":20})",100));assert(receiveNetworkCommand(message,0));assert(acceptControlCommand(message,2));registerWebSession(0,300);assert(takeControlStops()==2);
  ControlPolicy rollover;rollover.ticket=0xfffffffe;rollover.stop(1);assert(rollover.accept(++rollover.ticket,1,0,0,0));assert(rollover.accept(++rollover.ticket,1,0,0,0));
  const auto a=ipv4(192,168,4,1),b=ipv4(192,168,8,1),c=ipv4(172,31,254,1);
  assert(selectApAddress(a,ipv4(192,168,2,99),0xffffff00)==a);
  assert(selectApAddress(a,ipv4(192,168,4,99),0xffffff00)==b);
  assert(selectApAddress(a,ipv4(192,168,2,99),0xffff0000)==c);
  assert(selectApAddress(a,ipv4(10,1,1,1),0)==0);
  auto gate=[](const std::string& s){return inspectHttpRequest(s.data(),s.size());};
  assert(gate("GET / HTTP/1.1\r\nHost: 192.168.4.1\r\n\r\n")==1);
  assert(gate("GET / HTTP/1.1\r\nHost: x\r\n")==0);
  assert(gate(std::string(3072,'x'))==-431);
  assert(gate("POST /api/config HTTP/1.1\r\nHost: x\r\nContent-Length: 2000\r\nContent-Type: application/json\r\n\r\n")==-413);
  std::string request="POST /api/command HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n";
  assert(gate(request)==0);assert(gate(request+"{}")==1);
  assert(gate("POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n")==-400);
  assert(gate("GET / HTTP/1.1\r\nHost: x\r\nHost: y\r\n\r\n")==-400);
  assert(gate("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\nContent-Length: 2\r\n\r\n{}")==-400);
  assert(gate("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n")==-400);
  assert(gate("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\nContent-Type: multipart/form-data\r\n\r\n")==-415);

  // A POST split across TCP packets must progress without requiring MSG_PEEK
  // to return the header and body together. Other slots remain serviceable.
  HttpRequestBuffer idle, fragmented, complete;
  auto append=[](HttpRequestBuffer& buffer,const std::string& part){assert(part.size()<=buffer.remaining());memcpy(buffer.writePointer(),part.data(),part.size());buffer.commit(part.size());return buffer.inspect();};
  assert(idle.inspect()==0);
  assert(append(fragmented,request)==0);
  assert(append(complete,"GET /api/status HTTP/1.1\r\nHost: 192.168.4.1\r\n\r\n")==1);
  assert(append(fragmented,"{")==0);
  assert(append(fragmented,"}")==1);
  assert(idle.inspect()==0);
  fragmented.clear();
  const std::string packet=request+"{}";
  for(size_t i=0;i<packet.size();++i)assert(append(fragmented,packet.substr(i,1))==(i+1==packet.size()?1:0));
  fragmented.clear();assert(fragmented.size()==0 && fragmented.remaining()==4096);
  std::cout<<"PASS: web validation, ownership, disconnect, stale/queued stops, session replacement, subnet overlap, bounded HTTP\n";
}
