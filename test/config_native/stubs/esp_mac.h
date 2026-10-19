#pragma once
#include <Arduino.h>
#define ESP_OK 0
#define ESP_MAC_ETH 3
inline int esp_read_mac(uint8_t* p, int type) {
  if (type!=ESP_MAC_ETH) return -1;
  uint8_t mac[6]={0x24,0x6f,0x28,1,2,3}; memcpy(p,mac,6); return ESP_OK;
}
