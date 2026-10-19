#include <device_config.h>
#include <TCP.h>
#include <relay.h>
#include <encoder.h>
#include <serial_ports.h>
#include <ctype.h>
#include <string.h>
// 移除对 w5500.h 的包含，避免冲突
// #include <w5500.h>

#ifndef ENABLE_NETWORK_DEBUG
#define ENABLE_NETWORK_DEBUG 0
#endif

#if ENABLE_NETWORK_DEBUG
#define NET_PRINT(...) DEBUG_SERIAL.print(__VA_ARGS__)
#define NET_PRINTLN(...) DEBUG_SERIAL.println(__VA_ARGS__)
#define NET_PRINTF(...) DEBUG_SERIAL.printf(__VA_ARGS__)
#else
#define NET_PRINT(...)
#define NET_PRINTLN(...)
#define NET_PRINTF(...)
#endif

// 1. 先定义常量 (Constants)
const int serverPort = 8888;
const unsigned long HEARTBEAT_INTERVAL = 100;

// 2. 定义服务器 IP 地址 (Server IP Address)


// 3. 声明 WiFi 客户端对象 (WiFi Client object)
WiFiClient currentClient;

// 4. 其他全局变量
unsigned long lastHeartbeat_wifi = 0; // 建议初始化为 0
unsigned long lastConnectTime_wifi = 0;
const unsigned long RECONNECT_INTERVAL = 5000; // 5秒重连间隔
unsigned long lastWiFiReconnectAttempt = 0; // 新增：记录上次WiFi重连尝试时间
//const unsigned long RECONNECT_INTERVAL = 10000; // 5秒重连间隔
const unsigned long WIFI_RECONNECT_INTERVAL = 6000; // WiFi重连间隔
const int WIFI_TCP_CONNECT_TIMEOUT_MS = 300;
const size_t WIFI_COMMAND_BUFFER_SIZE = 256;
char wifiCommandBuffer[WIFI_COMMAND_BUFFER_SIZE];
size_t wifiCommandIndex = 0;
bool wifiWasConnected = false;
bool tcpWasConnected = false;


// 5. 固定的 SSID/Password (STA模式)


// 根据编译宏选择不同的设备身份与服务器配置
// LEFT / RIGHT 用于区分左右两侧设备，text 用于本地调试
#if defined(DEVICE_PROFILE_LEFT)
IPAddress serverIP(192, 168, 4, 1);
const char* ssid = "NanoAP120";
const char* password = "qazwsxedc";
#endif

#if defined(DEVICE_PROFILE_TEXT)
IPAddress serverIP(192, 168, 2, 48);
const char* ssid = "CASOASIS";
const char* password = "qazwsxedc";
#endif

#if defined(DEVICE_PROFILE_RIGHT)
IPAddress serverIP(192, 168, 4, 1);
const char* ssid = "NanoAP120";
const char* password = "qazwsxedc";
#endif

static const char* wifiStatusName(wl_status_t status) {
  switch (status) {
    case WL_CONNECTED:
      return "WL_CONNECTED";
    case WL_NO_SSID_AVAIL:
      return "WL_NO_SSID_AVAIL";
    case WL_CONNECT_FAILED:
      return "WL_CONNECT_FAILED";
    case WL_CONNECTION_LOST:
      return "WL_CONNECTION_LOST";
    case WL_DISCONNECTED:
      return "WL_DISCONNECTED";
    case WL_IDLE_STATUS:
      return "WL_IDLE_STATUS";
    default:
      return "WL_UNKNOWN";
  }
}

static void logWifiConnected() {
  NET_PRINT("[WiFi] connected ssid=");
  NET_PRINT(ssid);
  NET_PRINT(" ip=");
  NET_PRINT(WiFi.localIP());
  NET_PRINT(" rssi=");
  NET_PRINT(WiFi.RSSI());
  NET_PRINTLN("dBm");
}

static void logWifiDisconnected(wl_status_t status) {
  NET_PRINT("[WiFi] disconnected status=");
  NET_PRINTLN(wifiStatusName(status));
}

static void resetWifiCommandBuffer() {
  wifiCommandIndex = 0;
  wifiCommandBuffer[0] = '\0';
}

static void resetNetworkCommandBuffer(char* buffer, size_t& bufferIndex) {
  bufferIndex = 0;
  buffer[0] = '\0';
}

static char* trimCommand(char* command) {
  while (*command != '\0' && isspace(static_cast<unsigned char>(*command))) {
    command++;
  }

  char* end = command + strlen(command);
  while (end > command && isspace(static_cast<unsigned char>(*(end - 1)))) {
    *(--end) = '\0';
  }

  return command;
}

static void handleNetworkCommandLine(
    Client& networkClient,
    NetworkSource source,
    char* buffer,
    size_t& bufferIndex) {
  buffer[bufferIndex] = '\0';
  char* command = trimCommand(buffer);

  if (*command != '\0') {
    if (enqueueNetworkCommand(source, command)) {
      networkClient.println("{\"status\":\"ok\"}");
    } else {
      networkClient.println("{\"status\":\"error\",\"reason\":\"queue_full\"}");
    }
    networkClient.flush();
  }

  resetNetworkCommandBuffer(buffer, bufferIndex);
}

void readNetworkCommands(
    Client& networkClient,
    NetworkSource source,
    char* buffer,
    size_t bufferSize,
    size_t& bufferIndex) {
  while (networkClient.available()) {
    char c = static_cast<char>(networkClient.read());

    if (c == '\r') {
      continue;
    }

    if (c == '\n') {
      handleNetworkCommandLine(networkClient, source, buffer, bufferIndex);
      continue;
    }

    if (bufferIndex < bufferSize - 1) {
      buffer[bufferIndex++] = c;
    } else {
      resetNetworkCommandBuffer(buffer, bufferIndex);
      networkClient.println("{\"status\":\"error\",\"reason\":\"command_too_long\"}");
      networkClient.flush();
    }
  }
}

void sendPCBClimberRegistration(Client& networkClient) {
  String connectMsg = "{\"type\":\"pcb_climber\", \"cmd\":{\"action\":\"setType\",\"id\":";
  connectMsg += deviceId();
  connectMsg += "}}\n";
  networkClient.print(connectMsg);
  networkClient.flush();
}

/**
 * @brief 初始化 WiFi STA 模式并连接 AP
 * 
 * 设置 ESP32 为 STA 模式，连接指定 SSID，最多等待 10 秒。
 * 连接成功后打印本地 IP，失败则报错。
 */
void TCP_setup()
{
#if ENABLE_NETWORK_DEBUG
  DEBUG_SERIAL.begin(DEBUG_BAUD_RATE);
#endif
  NET_PRINTLN("\n[BOOT] ESP32 STA + TCP client");
  NET_PRINT("[WiFi] begin ssid=");
  NET_PRINTLN(ssid);
  NET_PRINT("[TCP] server=");
  NET_PRINT(serverIP);
  NET_PRINT(":");
  NET_PRINTLN(serverPort);
  WiFi.persistent(false);
  WiFi.setSleep(false);
  
  // 设置为 STA 模式
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  
  // 只发起连接，不在 setup() 阻塞等待，避免网络异常拖住硬件初始化。
  WiFi.begin(ssid, password);
  lastWiFiReconnectAttempt = millis();
  lastConnectTime_wifi = millis() - RECONNECT_INTERVAL;
}

/**
 * @brief TCP 客户端主循环逻辑
 * 
 * 非阻塞式状态机处理：
 * 1. 若 WiFi 断开，按 WIFI_RECONNECT_INTERVAL 间隔尝试重连；
 * 2. 若 TCP 未连接，按 RECONNECT_INTERVAL 间隔尝试连接服务器，成功后发送设备注册信息；
 * 3. 若 TCP 已连接，将服务器下发的完整 JSON 指令放入主任务消息队列；
 * 4. 周期性调用 sendPCBClimberStatus() 上报设备综合状态。
 * 
 * 注意：此函数必须在主循环中高频调用，不可阻塞。
 */
void loop_TCP()
{
  unsigned long now = millis();
  wl_status_t wifiStatus = WiFi.status();

    // 步骤1：WiFi 断线检测与自动重连
    if (wifiStatus != WL_CONNECTED) {
    if (wifiWasConnected) {
      logWifiDisconnected(wifiStatus);
      wifiWasConnected = false;
      tcpWasConnected = false;
    }
    if (now - lastWiFiReconnectAttempt >= WIFI_RECONNECT_INTERVAL) {
      NET_PRINT("[WiFi] retry ssid=");
      NET_PRINTLN(ssid);
      WiFi.begin(ssid, password);
      lastWiFiReconnectAttempt = now;
    }
    return; // 如果WiFi未连接，不处理TCP连接
  }

  if (!wifiWasConnected) {
    logWifiConnected();
    wifiWasConnected = true;
  }

  // 步骤2：TCP 未连接时，定时尝试连接服务器
  if (!currentClient.connected()) {
    if (tcpWasConnected) {
      NET_PRINTLN("[TCP] disconnected");
      tcpWasConnected = false;
    }
    resetWifiCommandBuffer();
    currentClient.stop(); 
    if (now - lastConnectTime_wifi >= RECONNECT_INTERVAL) {
      NET_PRINT("[TCP] connecting server=");
      NET_PRINT(serverIP);
      NET_PRINT(":");
      NET_PRINTLN(serverPort);
      if (currentClient.connect(serverIP, serverPort, WIFI_TCP_CONNECT_TIMEOUT_MS)) {
        NET_PRINT("[TCP] connected server=");
        NET_PRINT(serverIP);
        NET_PRINT(":");
        NET_PRINTLN(serverPort);
        tcpWasConnected = true;
        currentClient.setTimeout(20);
        lastHeartbeat_wifi = now;
        lastConnectTime_wifi = now;
        
        // 发送初始注册消息，告知服务器本设备类型与 ID
        sendPCBClimberRegistration(currentClient);
      } else {
        NET_PRINTLN("[TCP] connect failed");
        lastConnectTime_wifi = now;
      }
    }
  } else {
    // 步骤3：TCP 已连接，处理下行指令与上行状态上报
    
    // 按字节读取，只有收到换行后才解析，避免 readStringUntil() 阻塞主循环。
    readNetworkCommands(
        currentClient,
        NetworkSource::WIFI,
        wifiCommandBuffer,
        WIFI_COMMAND_BUFFER_SIZE,
        wifiCommandIndex);
    
    // 步骤4：周期性发送心跳/状态包（当前使用 pcb_status 代替简单心跳）
    //sendHeartbeat();
    sendPCBClimberStatus();
  }
}

/**
 * @brief 发送简单心跳包（当前已弃用，被 sendPCBClimberStatus 取代）
 */
void sendHeartbeat() {
  if (currentClient && currentClient.connected() && (millis() - lastHeartbeat_wifi > HEARTBEAT_INTERVAL)) {
    String heartbeatMsg = "{\"action\":\"heartbeat\",\"sensor_id\":";
    heartbeatMsg += deviceId();
    heartbeatMsg += "}\n";
    currentClient.print(heartbeatMsg);
    currentClient.flush();
    lastHeartbeat_wifi = millis();
    //Serial.println("→ 心跳包已发送");
  }
}

/**
 * @brief 发送 PCB 爬绳机综合状态包
 * 
 * 组装包含以下信息的 JSON 并上报服务器：
 * - 爬绳机状态（速度 pwm_now、电压 voltage）
 * - 串口推杆连接状态、当前位置和错误信息
 * - 编码器累计脉冲数（pulsecount）与脉冲速度（pulsespeed）
 * 
 * 上报周期由 HEARTBEAT_INTERVAL（100ms）控制。
 */
void sendPCBClimberStatus(Client& networkClient, unsigned long& lastHeartbeat) {
  if (networkClient && networkClient.connected() && (millis() - lastHeartbeat > HEARTBEAT_INTERVAL)) {
    const NetworkStatusSnapshot status = getNetworkStatusSnapshot();

    // 获取当前设备状态字符串
    String climberDir = "stop";
    
    // 根据 currentClimberState 枚举值转换为可读字符串
    switch(static_cast<DeviceState>(status.climberState)) {
      case STATE_CLIMBER_UP:
        climberDir = "up";
        break;
      case STATE_CLIMBER_DOWN:
        climberDir = "down";
        break;
      default:
        climberDir = "stop";
        break;
    }
    
    // 组装 JSON 状态包
    String statusMsg = "{\"type\":\"pcb_climber\", \"cmd\":{\"action\":\"pcb_status\", \"id\":";
    statusMsg += deviceId();
    statusMsg += ", \"climber_status\":{\"connected\":";
    statusMsg += status.climberConnected ? "true" : "false";
    statusMsg += ",\"speed\":\"";
    statusMsg += status.commandSpeed;
    statusMsg += "%\"";
    statusMsg += ",\"pwm\":";
    statusMsg += status.pwm;
    statusMsg += ",\"pwm_max\":";
    statusMsg += status.pwmMax;
    statusMsg += ",\"voltage\":";
    statusMsg += status.voltage;
    statusMsg += ",\"current\":";
    statusMsg += status.current;
    statusMsg += ",\"target_power\":\"";
    statusMsg += status.commandPower;
    statusMsg += "%\"";
    statusMsg += ",\"actual_power\":";
    statusMsg += status.actualPower;
    statusMsg += ",\"fault\":\"";
    statusMsg += status.climberFault;
    statusMsg += "\",\"status_now\":\"";
    statusMsg += climberDir;
    statusMsg += "\"";
    statusMsg += "}";
    const char* ganziKeys[] = {"ganzi1_status", "ganzi2_status", "ganzi_status"};
    for (size_t field = 0; field < 3; ++field) {
      const auto& ganzi = status.ganzi[field == 0 ? 0 : 1];
      statusMsg += ", \"";
      statusMsg += ganziKeys[field];
      statusMsg += "\":{\"connected\":";
      statusMsg += ganzi.connected ? "true" : "false";
      statusMsg += ",\"distance\":";
      if (ganzi.connected && ganzi.distanceValid) {
        statusMsg += String(ganzi.distance, 1);
      } else {
        statusMsg += "null";
      }
      statusMsg += ",\"error\":";
      if (!ganzi.connected || !ganzi.errorCodeValid ||
          ganzi.errorCode == 0) {
        statusMsg += "null";
      } else if (ganzi.errorCode == 1) {
        statusMsg += "\"out_of_sync\"";
      } else if (ganzi.errorCode == 2) {
        statusMsg += "\"overcurrent\"";
      } else {
        statusMsg += "null";
      }
      statusMsg += "}";
    }
    statusMsg += ", \"pulsecount\":";
    statusMsg += status.pulseCount;
    statusMsg += ", \"pulsespeed\":";
    statusMsg += status.pulseSpeed;
    statusMsg += "}}";  // 修改：将大括号移到正确的位置，使pulsecount和pulsespeed在cmd对象内
    
    statusMsg += "\n";


    networkClient.print(statusMsg);

    networkClient.flush();
    lastHeartbeat = millis();
    //Serial.println("→ PCB爬虫状态已发送: " + statusMsg);
  }
}

void sendPCBClimberStatus() {
  sendPCBClimberStatus(currentClient, lastHeartbeat_wifi);
}
