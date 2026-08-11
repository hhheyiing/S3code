#ifndef TCP_H
#define TCP_H

#include <Arduino.h>
#include <WiFi.h>
#include <Client.h>
#include <network_queue.h>

// ========== 设备配置选择 ==========
// Prefer selecting a profile from platformio.ini build_flags:
//   -DDEVICE_PROFILE_LEFT / -DDEVICE_PROFILE_RIGHT / -DDEVICE_PROFILE_TEXT
// The legacy LEFT/RIGHT/text macros are still accepted for compatibility.
#if defined(LEFT) && !defined(DEVICE_PROFILE_LEFT)
#define DEVICE_PROFILE_LEFT
#endif

#if defined(RIGHT) && !defined(DEVICE_PROFILE_RIGHT)
#define DEVICE_PROFILE_RIGHT
#endif

#if defined(text) && !defined(DEVICE_PROFILE_TEXT)
#define DEVICE_PROFILE_TEXT
#endif

#if !defined(DEVICE_PROFILE_LEFT) && !defined(DEVICE_PROFILE_RIGHT) && !defined(DEVICE_PROFILE_TEXT)
#define DEVICE_PROFILE_LEFT
#endif

#if (defined(DEVICE_PROFILE_LEFT) && defined(DEVICE_PROFILE_RIGHT)) || \
    (defined(DEVICE_PROFILE_LEFT) && defined(DEVICE_PROFILE_TEXT)) || \
    (defined(DEVICE_PROFILE_RIGHT) && defined(DEVICE_PROFILE_TEXT))
#error "Select exactly one device profile"
#endif

extern const int sensor_Id;
extern const char* ssid;
extern const char* password;



// TCP 服务器配置


extern WiFiServer server;
extern WiFiClient currentClient;
extern const int serverPort;

extern const unsigned long HEARTBEAT_INTERVAL;
extern unsigned long lastHeartbeat ;
// 服务器与客户端对象


 void TCP_setup();
 void sendHeartbeat();
 void sendPCBClimberRegistration(Client& networkClient);
 void readNetworkCommands(Client& networkClient, NetworkSource source, char* buffer, size_t bufferSize, size_t& bufferIndex);
 void sendPCBClimberStatus(Client& networkClient, unsigned long& lastHeartbeat);
 void loop_TCP();   
 void sendPCBClimberStatus() ;
#endif 
