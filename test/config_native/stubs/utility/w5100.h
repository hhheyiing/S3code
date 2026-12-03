#pragma once
#include <Arduino.h>
#include <vector>
enum SockCMD { Sock_OPEN=1, Sock_CLOSE=16, Sock_SEND=32, Sock_RECV=64 };
namespace SnMR { constexpr int MACRAW=4; }
namespace SnSR { constexpr int MACRAW=66; }
namespace SnIR { constexpr int SEND_OK=16, TIMEOUT=8; }
struct FakeW5100 {
  static constexpr uint16_t SSIZE=2048, SMASK=2047;
  uint8_t rx[2048]={},tx[2048]={},ip[4]={};
  uint16_t rd=0,wr=0,received=0;
  uint8_t state=0,ir=0;
  bool completeSend=true;
  unsigned sends=0;
  int getChip() {return 55;}
  uint16_t RBASE(int){return 0x6000;} uint16_t SBASE(int){return 0x8000;}
  void writeSnCR(int,SockCMD c){
    if(c==Sock_OPEN)state=66;
    if(c==Sock_CLOSE){state=0;rd=wr=received=0;}
    if(c==Sock_RECV)received=0;
    if(c==Sock_SEND){++sends;if(completeSend)ir=16;}
  }
  int readSnCR(int){return 0;}
  void writeSnMR(int,int){} int readSnSR(int){return state;}
  void setIPAddress(const uint8_t* p){memcpy(ip,p,4);}
  uint16_t readSnTX_FSR(int){return 2048;}
  uint16_t readSnTX_WR(int){return wr;} void writeSnTX_WR(int,uint16_t v){wr=v;}
  void writeSnIR(int,uint8_t v){ir &= ~v;} uint8_t readSnIR(int){return ir;}
  uint16_t readSnRX_RSR(int){return received;}
  uint16_t readSnRX_RD(int){return rd;} void writeSnRX_RD(int,uint16_t v){rd=v;}
  void read(uint16_t addr,uint8_t* p,uint16_t n){for(int i=0;i<n;++i)p[i]=rx[(addr-0x6000+i)&2047];}
  void write(uint16_t addr,const uint8_t* p,uint16_t n){for(int i=0;i<n;++i)tx[(addr-0x8000+i)&2047]=p[i];}
};
inline FakeW5100 W5100;
