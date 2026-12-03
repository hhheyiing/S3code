#include <cassert>
#include <iostream>
#include <device_config.h>
uint8_t localMac[6]={2,0,0,0,0,0};
IPAddress temporaryIP(localMac);
void deviceMac(uint8_t* p){memcpy(p,localMac,6);}
void deviceSetTemporaryIP(IPAddress ip){temporaryIP=ip;}
#include "../../lib/mylib/src/provision_address.cpp"
void injectConflict() {
  uint8_t frame[44]={};frame[1]=44;
  frame[14]=8;frame[15]=6;frame[17]=1;frame[18]=8;
  frame[20]=6;frame[21]=4;frame[23]=2;
  frame[24]=4;
  memcpy(frame+30,candidate,4);
  for(int i=0;i<44;++i)W5100.rx[(W5100.rd+i)&2047]=frame[i];
  W5100.received=44;
}
int main(){
  assert(!provisionAddressLoop());
  assert(probes==1 && !assigned);
  assert(W5100.tx[12]==8 && W5100.tx[13]==6 && W5100.tx[28]==0);
  injectConflict();fakeTime=100;
  assert(!provisionAddressLoop());assert(candidate[3]==201 && probes==0);
  fakeTime=1100;assert(!provisionAddressLoop());
  fakeTime=2100;assert(!provisionAddressLoop());
  fakeTime=3100;assert(!provisionAddressLoop());
  fakeTime=4100;assert(!provisionAddressLoop());
  assert(assigned && temporaryIP[3]==201);
  assert(provisionAddressLoop());
  injectConflict();assert(!provisionAddressLoop());assert(!assigned && candidate[3]==202);
  Ethernet.up=false;assert(!provisionAddressLoop());assert(!opened);
  Ethernet.up=true;assert(!provisionAddressLoop());
  W5100.completeSend=false; sending=false; deadline=fakeTime;
  provisionAddressLoop();fakeTime+=301;assert(!provisionAddressLoop());assert(!opened);
  std::cout << "PASS: ARP frame, probes, conflict reselection, assignment, ongoing conflict, link loss, TX timeout\n";
}
