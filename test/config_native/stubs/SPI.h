#pragma once
#define SPI_ETHERNET_SETTINGS 0
struct FakeSPI { void beginTransaction(int) {} void endTransaction() {} };
inline FakeSPI SPI;
