#pragma once
#include <Arduino.h>
#include <IPAddress.h>

bool deviceConfigBegin();
void deviceConfigLoop();
int deviceId();
IPAddress deviceIP();
IPAddress deviceServerIP();
void deviceMac(uint8_t* mac);

bool handleDeviceConfigCommand(const char* input, bool managementConnection, String& response);

bool deviceIsConfigured();
void deviceSetTemporaryIP(IPAddress ip);
String deviceManagementReport();

bool deviceRestartPending();
bool deviceRestartDue();

String deviceWifiSsid();
String deviceWifiPassword();
IPAddress deviceWifiServerIP();
String deviceSaveConfig(const char* input);
void deviceScheduleRestart();

uint32_t deviceClimberStopTimeoutMs();
