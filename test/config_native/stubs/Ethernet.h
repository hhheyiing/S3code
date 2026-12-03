#pragma once
#include <IPAddress.h>
#define LinkOFF 0
struct FakeEthernet { bool up=true; int linkStatus() { return up?1:0; } };
inline FakeEthernet Ethernet;
