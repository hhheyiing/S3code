# ESP32-S3 爬绳机控制系统 — Code Wiki

> **项目类型**：PlatformIO 嵌入式固件  
> **目标平台**：ESP32-S3-DevKitC-1 (Espressif ESP32-S3, 8 MB QD, No PSRAM)  
> **开发框架**：Arduino (ESP32)  
> **主频**：240 MHz  

---

## 目录

1. [项目概述](#1-项目概述)
2. [仓库目录结构](#2-仓库目录结构)
3. [硬件平台与编译配置](#3-硬件平台与编译配置)
4. [模块架构与依赖关系](#4-模块架构与依赖关系)
5. [主程序生命周期](#5-主程序生命周期)
6. [模块详细说明](#6-模块详细说明)
   - 6.1 [TCP 通信模块 (tcp)](#61-tcp-通信模块-tcp)
   - 6.2 [继电器与执行器控制 (relay)](#62-继电器与执行器控制-relay)
   - 6.3 [爬绳机串口数据解析 (climber)](#63-爬绳机串口数据解析-climber)
   - 6.4 [编码器测速模块 (encoder)](#64-编码器测速模块-encoder)
   - 6.5 [杆子 485 距离控制 (ganzi485)](#65-杆子-485-距离控制-ganzi485)
   - 6.6 [W5500 以太网备用通道 (w5500)](#66-w5500-以太网备用通道-w5500)
   - 6.7 [舵机串口指令 (servo)](#67-舵机串口指令-servo)
7. [GPIO 引脚分配表](#7-gpio-引脚分配表)
8. [通信协议规范](#8-通信协议规范)
   - 8.1 [上位机 → 设备 JSON 控制指令](#81-上位机--设备-json-控制指令)
   - 8.2 [设备 → 上位机状态上报](#82-设备--上位机状态上报)
   - 8.3 [爬绳机串口协议](#83-爬绳机串口协议)
   - 8.4 [杆子 485 串口协议](#84-杆子-485-串口协议)
9. [编译、烧录与调试](#9-编译烧录与调试)
10. [注意事项与约束](#10-注意事项与约束)

---

## 1. 项目概述

本项目是基于 ESP32-S3 的爬绳机（PCB Climber）控制固件，核心职责包括：

- **网络通信**：通过 **WiFi (STA)** 或 **W5500 以太网** 以 TCP 客户端方式连接上位机服务器，实现 JSON 指令收发与周期性状态上报。
- **执行器控制**：驱动继电器控制爬绳机电机（正转/反转/停止）、两组杆子（Ganzi1 / Ganzi2）伸缩、LED 指示灯。
- **状态采集**：
  - 通过串口读取爬绳机回传的实时 PWM、电流、电压数据。
  - 通过硬件正交编码器采集爬绳机运行脉冲与速度。
- **距离控制**：通过 485 协议向杆子驱动器发送目标位移指令（单位 cm）。
- **看门狗保护**：启用 ESP32 任务看门狗，防止主循环卡死。

---

## 2. 仓库目录结构

```
S3code/
├── .pio/                          # PlatformIO 构建产物与依赖缓存
│   ├── build/
│   └── libdeps/
│       └── esp32-s3-devkitc-1/    # 自动下载的第三方库
│           ├── ArduinoJson/       # JSON 序列化/反序列化
│           ├── ESP32Encoder/      # ESP32 硬件编码器驱动
│           └── Ethernet/          # W5500 以太网库
├── .vscode/                       # VS Code 配置（IntelliSense、调试器）
│   ├── c_cpp_properties.json
│   ├── extensions.json
│   └── launch.json
├── include/                       # 公共头文件目录（当前为空）
├── lib/
│   └── mylib/
│       └── src/                   # 自定义业务库
│           ├── TCP.h / TCP.cpp
│           ├── relay.h / relay.cpp
│           ├── climber.h / climber.cpp
│           ├── encoder.h / encoder.cpp
│           ├── ganzi485.h / ganzi485.cpp
│           ├── w5500.h / w5500.cpp
│           └── servo.h / servo.cpp
├── src/
│   └── main.cpp                   # 应用程序入口
├── test/                          # 测试目录（当前为空）
├── platformio.ini                 # PlatformIO 项目配置
├── SCH_Schematic1_2026-07-24.pdf  # 硬件原理图
└── CODE_WIKI.md                   # 本文档
```

---

## 3. 硬件平台与编译配置

**platformio.ini** 关键配置：

| 配置项 | 值 | 说明 |
|--------|-----|------|
| `platform` | `espressif32` | Espressif ESP32 平台 |
| `board` | `esp32-s3-devkitc-1` | 开发板型号 |
| `framework` | `arduino` | Arduino 框架 |
| `monitor_speed` | `115200` | 串口监视器波特率 |
| `build_flags` | `-DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=0` | USB 模式配置 |
| `lib_deps` | `ArduinoJson@^7.2.2` | JSON 库 |
| | `Ethernet@^2.0.2` | W5500 以太网库 |
| | `ESP32Encoder@^0.12.0` | 编码器库 |

---

## 4. 模块架构与依赖关系

```
┌─────────────────────────────────────────────────────────────┐
│                        main.cpp                              │
│  ┌─────────┐ ┌─────────┐ ┌─────────┐ ┌─────────┐            │
│  │ TCP     │ │ relay   │ │ climber │ │ encoder │            │
│  │ (WiFi)  │ │ (GPIO)  │ │ (UART)  │ │ (Timer) │            │
│  └────┬────┘ └────┬────┘ └────┬────┘ └────┬────┘            │
│       │           │           │           │                 │
│  ┌────┴────┐ ┌────┴────┐ ┌────┴────┐ ┌────┴────┐            │
│  │ w5500   │ │ ganzi485│ │ servo   │ │         │            │
│  │(SPI ETH)│ │ (UART)  │ │ (UART1) │ │         │            │
│  └─────────┘ └─────────┘ └─────────┘ └─────────┘            │
└─────────────────────────────────────────────────────────────┘
```

**头文件依赖图（简化）**：

- `main.cpp` → `relay.h`, `TCP.h`, `climber.h`, `w5500.h`, `ganzi485.h`, `encoder.h`
- `TCP.cpp` → `relay.h`, `encoder.h`
- `relay.cpp` → `climber.h`, `TCP.h`, `ArduinoJson.h`, `ganzi485.h`
- `climber.cpp` → `w5500.h`
- `w5500.cpp` → `relay.h`（调用 `processJsonCommand`）
- `ganzi485.cpp` → 无自定义依赖
- `encoder.cpp` → `ESP32Encoder.h`, `esp_timer.h`
- `servo.cpp` → `servo.h`（内含 UART1 引脚与指令数组定义）

> **注意**：部分头文件存在循环包含风险（如 `climber.h` 包含 `relay.h`，`relay.h` 又包含 `climber.h`），实际编译通过 `#ifndef` 宏保护未产生问题，但建议后续重构解耦。

---

## 5. 主程序生命周期

### setup()

1. **看门狗初始化**：`esp_task_wdt_init(5, true)` — 超时 5 秒，触发系统复位。
2. **TCP_setup()**：初始化 WiFi STA，连接 AP，建立 TCP 客户端。
3. **relay_setup()**：配置 GPIO 模式并默认输出低电平；初始化时执行 `Ganzi1_in()` / `Ganzi2_in()`，3 秒后停止。
4. **climber_setup()**：初始化串口接收缓冲区，发送 `check\r\n`。
5. **W5500_setup()**：初始化 SPI 与 W5500 以太网模块。
6. **sendMoveCommand(Serial, 0)**：初始化时向杆子发送 0 cm 指令（实际效果为停止/归零逻辑）。
7. **encoder_setup()**：初始化编码器引脚与 `esp_timer` 周期中断（100 ms）。

### loop()

```cpp
void loop() {
    loop_TCP();          // 处理 WiFi TCP 连接、接收指令、发送状态
    esp_task_wdt_reset();// 喂狗
    loop_read();         // 读取爬绳机串口数据并解析
    checkTimeouts();     // 检查 Climber 运行超时（8s），自动切断
    esp_task_wdt_reset();// 喂狗
    encoder_loop();      // 拷贝编码器中断数据到主循环
}
```

> `W5500_loop()` 当前在 `main.cpp` 中被注释掉，未实际参与主循环。

---

## 6. 模块详细说明

### 6.1 TCP 通信模块 (tcp)

**文件**：`lib/mylib/src/TCP.h`, `TCP.cpp`

**职责**：
- 以 **STA 模式** 连接指定 WiFi，作为 **TCP 客户端** 连接固定 IP 的服务器。
- 接收服务器下发的 JSON 指令并转发给 `processJsonCommand()` 处理。
- 周期性（100 ms）上报设备综合状态（`pcb_status`）。

**关键配置宏**：

| 宏 | 作用 |
|----|------|
| `LEFT` | 左侧设备编译目标，sensor_Id=2，服务器 IP 192.168.4.1 |
| `RIGHT` | 右侧设备编译目标，sensor_Id=1，服务器 IP 192.168.4.1 |
| `text` | 调试/测试模式，sensor_Id=1，服务器 IP 192.168.26.207 |

> 当前仓库中 `LEFT` 已启用，`RIGHT` / `text` 被注释。

**核心函数**：

| 函数 | 说明 |
|------|------|
| `TCP_setup()` | 初始化 Serial（115200），设置 WiFi STA，连接 AP，最多等待 10 秒 |
| `loop_TCP()` | 主循环调用：WiFi 断线重连、TCP 断线重连、读取服务器数据、调用 `sendPCBClimberStatus()` |
| `sendHeartbeat()` | 发送简单心跳 JSON（当前被 `sendPCBClimberStatus` 取代） |
| `sendPCBClimberStatus()` | 组装并发送完整状态包，包含 climber 速度/电压、杆子方向、编码器脉冲与速度 |

**状态上报 JSON 结构示例**：
```json
{
  "type": "pcb_climber",
  "cmd": {
    "action": "pcb_status",
    "id": 2,
    "climber_status": {"speed": 120, "voltage": 24.5},
    "waice1_status": {"dir": "in"},
    "waice2_status": {"dir": "stop"},
    "pulsecount": 15000,
    "pulsespeed": 300
  }
}
```

---

### 6.2 继电器与执行器控制 (relay)

**文件**：`lib/mylib/src/relay.h`, `relay.cpp`

**职责**：
- 控制 7 路 GPIO 输出：LED、Ganzi1（杆子1进出）、Ganzi2（杆子2进出）、Climber（爬绳机上下）。
- 解析上位机下发的 JSON 控制指令。
- 提供运行超时保护（Climber 8 秒自动断电）。

**GPIO 定义**：

| 设备 | 引脚 | 有效电平逻辑 |
|------|------|-------------|
| LED | 48 | HIGH = 亮 |
| Ganzi1 进 | 20 | HIGH = 进 |
| Ganzi1 出 | 19 | HIGH = 出 |
| Ganzi2 进 | 47 | HIGH = 进 |
| Ganzi2 出 | 21 | HIGH = 出 |
| Climber 上 | 10 | HIGH = 上 |
| Climber 下 | 11 | HIGH = 下 |

**设备状态枚举**：

```cpp
enum DeviceState {
    STATE_STOPPED,
    STATE_GANZI1_OUT,
    STATE_GANZI1_IN,
    STATE_GANZI2_OUT,
    STATE_GANZI2_IN,
    STATE_CLIMBER_UP,
    STATE_CLIMBER_DOWN
};
```

**核心函数**：

| 函数 | 说明 |
|------|------|
| `relay_setup()` | 初始化 GPIO 为输出并置低；初始化时杆子自动收回 3 秒 |
| `LED_on() / LED_off()` | LED 控制 |
| `Ganzi1_out() / Ganzi1_in() / Ganzi1_stop()` | 杆子1 伸缩控制 |
| `Ganzi2_out() / Ganzi2_in() / Ganzi2_stop()` | 杆子2 伸缩控制 |
| `Climber_up() / Climber_down() / Climber_off()` | 爬绳机 上/下/停止（停止时先双高 100ms 再双低，用于制动） |
| `checkTimeouts()` | 主循环调用：若 Climber 运行超过 8 秒，自动 `Climber_off()` 并 `setspeed(0)` |
| `processJsonCommand(jsonStr)` | 使用 ArduinoJson 解析 JSON 字符串，匹配字段后调用对应动作函数 |

**JSON 控制指令字段**：

| JSON 字段 | 类型 | 取值 | 动作 |
|-----------|------|------|------|
| `LED` | string | `"on"` / `"off"` | LED 开关 |
| `Ganzi1` | string | `"out"` / `"in"` / `"stop"` | 杆子1 控制 |
| `Ganzi2` | string | `"out"` / `"in"` / `"stop"` | 杆子2 控制 |
| `Climber` | string | `"up"` / `"down"` / `"stop"` | 爬绳机 控制 |
| `setspeed` | int | 任意整数 | 调用 `setspeed(speedVal)` 并同步 Climber 状态 |
| `ganzi_distance` | int | 0 ~ 50 (cm) | 调用 `sendMoveCommand(Serial, distance)` 发送 485 位移指令 |

---

### 6.3 爬绳机串口数据解析 (climber)

**文件**：`lib/mylib/src/climber.h`, `climber.cpp`

**职责**：
- 通过 `Serial`（USB/UART0，115200）与爬绳机控制器通信。
- 读取爬绳机周期性发送的状态文本，解析出 PWM 设定值、实际值、电流、电压。
- 将解析结果存入全局变量，供 TCP 上报模块读取。

**全局状态变量**：

| 变量 | 类型 | 说明 |
|------|------|------|
| `pwm_now` | int | 当前 PWM 输出值 |
| `pwm_set` | int | 设定 PWM 值 |
| `current` | float | 当前电流 (A) |
| `voltage` | float | 当前电压 (V) |

**核心函数**：

| 函数 | 说明 |
|------|------|
| `climber_setup()` | 初始化串口接收缓冲区，发送 `"check\r\n"` |
| `loop_read()` | 主循环调用：读取 Serial 数据到 `recvBuffer`，以 `\n` 为分隔符触发解析 |
| `processCommand(command)` | 使用 `strstr` + `atoi/atof` 解析 `PWM_now=`、`set=`、`current=`、`voltage=` 键值对 |

**爬绳机状态文本格式示例**：
```text
PWM_now=120 set=150 current=2.35 voltage=24.1
```

---

### 6.4 编码器测速模块 (encoder)

**文件**：`lib/mylib/src/encoder.h`, `encoder.cpp`

**职责**：
- 使用 ESP32 硬件正交解码器读取编码器脉冲（A/B 相）。
- 利用 `esp_timer` 高精度硬件定时器，每 **100 ms** 中断一次，计算脉冲增量（速度）。
- 使用 **自旋锁 (portMUX)** 保护 64 位变量并发读写，防止数据撕裂。

**引脚定义**：

| 信号 | 引脚 | 说明 |
|------|------|------|
| ENCODER_PIN_A | 3 | A 相（带内部上拉） |
| ENCODER_PIN_B | 8 | B 相（带内部上拉） |

**全局变量**：

| 变量 | 类型 | 说明 |
|------|------|------|
| `currentCount` | volatile int64_t | 编码器累计脉冲总数 |
| `speedPulse` | volatile int64_t | 每 100ms 脉冲变化量（速度） |
| `newDataReady` | volatile bool | 定时器中断置位，通知主循环有新数据 |
| `printCount` / `printSpeed` | int64_t | 主循环安全拷贝后的打印/上报变量 |

**核心函数**：

| 函数 | 说明 |
|------|------|
| `encoder_setup()` | 初始化编码器（`attachFullQuad` 四倍频模式），创建并启动 `esp_timer` 周期中断 |
| `onTimer(arg)` | **ISR 回调**（`ARDUINO_ISR_ATTR`）：读取编码器值，计算 speedPulse，更新 currentCount，置位 newDataReady |
| `encoder_loop()` | 主循环调用：若 `newDataReady` 为真，进入临界区拷贝数据，清除标志位；外部进行串口打印或网络上报 |

> **注意**：`encoder_loop()` 内严禁使用 `delay()`，必须保持非阻塞，确保能及时响应中断标志位。

---

### 6.5 杆子 485 距离控制 (ganzi485)

**文件**：`lib/mylib/src/ganzi485.h`, `ganzi485.cpp`

**职责**：
- 通过 `Serial` 向杆子驱动器发送 485 协议数据包，控制杆子伸缩到指定距离（单位 cm）。
- 支持特殊指令：停止 (`-1`)、系统复位 (`-2`)。

**协议帧格式**：

| 字节 | 值 | 说明 |
|------|-----|------|
| 0 | `0xAA` | 帧头 |
| 1 | `0x07` | 数据长度（固定） |
| 2 | `0x80` | 指令码（运行到指定位置） |
| 3 | D0 | 百位 ASCII (`'0'` ~ `'9'`) |
| 4 | D1 | 十位 ASCII |
| 5 | D2 | 个位 ASCII |
| 6 | `'.'` (0x2E) | 小数点 |
| 7 | `'0'` (0x30) | 小数位固定为 0 |
| 8 | `0xFF` | 帧尾 |

**核心函数**：

| 函数 | 说明 |
|------|------|
| `sendMoveCommand(serialPort, distance_cm)` | 组装并发送 485 指令；`distance_cm < 0` 时发送停止/复位指令；最大值限制为 50 cm；发送前临时切换波特率为 38400，发送后恢复 115200 |

**特殊指令**：

| distance_cm | 发送数据 | 动作 |
|-------------|----------|------|
| `-1` | `AA 03 04 00 FF` | 停止 |
| `-2` | `AA 03 08 00 FF` | 系统复位 |

---

### 6.6 W5500 以太网备用通道 (w5500)

**文件**：`lib/mylib/src/w5500.h`, `w5500.cpp`

**职责**：
- 通过 **SPI** 驱动 W5500 以太网芯片，提供与 WiFi 并行的备用 TCP 网络通道。
- 当前在 `main.cpp` 中 **未启用**（`W5500_loop()` 被注释）。

**SPI 引脚定义**：

| 信号 | 引脚 |
|------|------|
| MY_CS | 38 |
| MY_SCK | 39 |
| MY_MOSI | 40 |
| MY_MISO | 41 |
| MY_RST | 42 |

**网络配置（根据 LEFT/RIGHT 宏切换）**：

| 宏 | MAC | 静态 IP |
|----|-----|---------|
| `LEFT` | `DE:AD:BE:EF:FE:ED` | 192.168.1.100 |
| `RIGHT` | `DE:AD:BE:EF:FE:EC` | 192.168.1.101 |

| 参数 | 值 |
|------|-----|
| 服务器 IP | 192.168.1.120 |
| 服务器端口 | 6666 |
| 网关 | 192.168.1.1 |
| 子网掩码 | 255.255.255.0 |

**核心函数**：

| 函数 | 说明 |
|------|------|
| `W5500_setup()` | 初始化 RST 引脚、SPI 总线、Ethernet 库，启动 DHCP/静态 IP |
| `W5500_loop()` | 检测网线连接状态 → 断线则关闭 socket；未连接则每 2 秒尝试 TCP 重连；已连接则读取数据并调用 `processJsonCommand` 解析 |

---

### 6.7 舵机串口指令 (servo)

**文件**：`lib/mylib/src/servo.h`, `servo.cpp`

**职责**：
- 通过 **UART1** 向舵机驱动板发送预定义指令序列：PING → 设置模式 → 动作1 → 动作2。
- 当前 `servo_setup()` **未被 main.cpp 调用**，属于预留/未启用模块。

**UART1 引脚**：

| 信号 | 引脚 |
|------|------|
| U1_RX | 18 |
| U1_TX | 17 |

**预定义指令数组**：

| 指令 | 数据 | 说明 |
|------|------|------|
| `cmd_ping` | `FF FF 01 02 01 FB` | PING |
| `cmd_mode` | `FF FF 01 04 03 1C 01 DA` | 设置模式 |
| `cmd_action1` | `FF FF 01 07 03 2A 08 00 00 C8 FA` | 动作指令 1 |
| `cmd_action2` | `FF FF 01 07 03 2A 0C 00 01 F4 C9` | 动作指令 2 |

**核心函数**：

| 函数 | 说明 |
|------|------|
| `servo_setup()` | 初始化 Serial1 (115200)，按顺序发送 4 条指令，每条间隔 1 秒 |

---

## 7. GPIO 引脚分配表

| 功能模块 | 信号名 | GPIO | 方向 | 备注 |
|----------|--------|------|------|------|
| **LED** | LED_pin | 48 | 输出 | HIGH = 亮 |
| **杆子1** | ganzi1_in_pin | 20 | 输出 | HIGH = 进 |
| | ganzi1_out_pin | 19 | 输出 | HIGH = 出 |
| **杆子2** | ganzi2_in_pin | 47 | 输出 | HIGH = 进 |
| | ganzi2_out_pin | 21 | 输出 | HIGH = 出 |
| **爬绳机** | climber_up_pin | 10 | 输出 | HIGH = 上升 |
| | climber_down_pin | 11 | 输出 | HIGH = 下降 |
| **编码器** | ENCODER_PIN_A | 3 | 输入 | 内部上拉，A 相 |
| | ENCODER_PIN_B | 8 | 输入 | 内部上拉，B 相 |
| **W5500 SPI** | MY_CS | 38 | 输出 | SPI 片选 |
| | MY_SCK | 39 | 输出 | SPI 时钟 |
| | MY_MOSI | 40 | 输出 | SPI 主出从入 |
| | MY_MISO | 41 | 输入 | SPI 主入从出 |
| | MY_RST | 42 | 输出 | W5500 复位 |
| **舵机 UART1** | U1_RX | 18 | 输入 | Serial1 RX |
| | U1_TX | 17 | 输出 | Serial1 TX |

---

## 8. 通信协议规范

### 8.1 上位机 → 设备 JSON 控制指令

设备通过 TCP（WiFi 或 W5500）接收以 `\n` 结尾的纯文本 JSON 指令。

| 字段 | 类型 | 取值范围 | 说明 |
|------|------|----------|------|
| `LED` | string | `"on"` / `"off"` | LED 开关 |
| `Ganzi1` | string | `"out"` / `"in"` / `"stop"` | 杆子1 控制 |
| `Ganzi2` | string | `"out"` / `"in"` / `"stop"` | 杆子2 控制 |
| `Climber` | string | `"up"` / `"down"` / `"stop"` | 爬绳机 方向控制 |
| `setspeed` | int | 任意整数 | 设置爬绳机速度（负值=下降，正值=上升） |
| `ganzi_distance` | int | `-2` / `-1` / `0~50` | 杆子位移：`-2`=复位，`-1`=停止，`0~50`=目标距离(cm) |

**示例**：
```json
{"LED":"on","Ganzi1":"out","Climber":"up","setspeed":100,"ganzi_distance":25}
```

### 8.2 设备 → 上位机状态上报

设备每 **100 ms** 向服务器发送一次状态 JSON（`sendPCBClimberStatus`）。

```json
{
  "type": "pcb_climber",
  "cmd": {
    "action": "pcb_status",
    "id": 2,
    "climber_status": {
      "speed": 120,
      "voltage": 24.5
    },
    "waice1_status": {
      "dir": "in"
    },
    "waice2_status": {
      "dir": "stop"
    },
    "pulsecount": 15000,
    "pulsespeed": 300
  }
}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `type` | string | 固定 `"pcb_climber"` |
| `cmd.action` | string | 固定 `"pcb_status"` |
| `cmd.id` | int | 设备 ID（LEFT=2, RIGHT=1） |
| `cmd.climber_status.speed` | int | 当前 PWM 值 (`pwm_now`) |
| `cmd.climber_status.voltage` | float | 当前电压 (`voltage`) |
| `cmd.waice1_status.dir` | string | 杆子1 方向：`"in"` / `"out"` / `"stop"` |
| `cmd.waice2_status.dir` | string | 杆子2 方向 |
| `cmd.pulsecount` | int64 | 编码器累计脉冲数 |
| `cmd.pulsespeed` | int64 | 编码器每 100ms 脉冲变化量 |

### 8.3 爬绳机串口协议

- **接口**：`Serial`（UART0，115200，8N1）
- **方向**：爬绳机控制器 → ESP32（单向回传）
- **格式**：纯文本键值对，以 `\n` 结尾

```text
PWM_now=120 set=150 current=2.35 voltage=24.1
```

| 键 | 类型 | 说明 |
|----|------|------|
| `PWM_now` | int | 当前实际 PWM |
| `set` | int | 设定 PWM |
| `current` | float | 电流 (A) |
| `voltage` | float | 电压 (V) |

### 8.4 杆子 485 串口协议

- **接口**：`Serial`（与爬绳机共用 UART0，通过临时切换波特率实现分时复用）
- **方向**：ESP32 → 杆子驱动器
- **波特率**：38400（发送期间），完成后恢复 115200

**正常运行指令**（移动到 `distance` cm，`0 <= distance <= 50`）：

```
AA 07 80 D0 D1 D2 2E 30 FF
```

- `D0/D1/D2`：距离的百、十、个位 ASCII 字符（如 `25` cm → `'0'`, `'2'`, `'5'`）
- `2E`：小数点 `'.'`
- `30`：小数位 `'0'`

**停止指令**：
```
AA 03 04 00 FF
```

**复位指令**：
```
AA 03 08 00 FF
```

---

## 9. 编译、烧录与调试

### 环境要求

- [PlatformIO IDE](https://platformio.org/platformio-ide)（VS Code 插件）或 PlatformIO Core CLI
- USB 数据线连接 ESP32-S3-DevKitC-1

### 编译与上传

```bash
# 编译
pio run

# 上传到开发板
pio run --target upload

# 打开串口监视器
pio device monitor --baud 115200
```

### 切换设备类型（LEFT / RIGHT / text）

修改 `lib/mylib/src/TCP.h` 顶部宏定义：

```cpp
#define LEFT      // 启用左侧设备配置
// #define RIGHT  // 启用右侧设备配置
// #define text   // 启用调试模式
```

不同宏影响的配置：

| 配置项 | LEFT | RIGHT | text |
|--------|------|-------|------|
| sensor_Id | 2 | 1 | 1 |
| WiFi SSID | NanoAP120 | NanoAP120 | heyiping |
| TCP 服务器 IP | 192.168.4.1 | 192.168.4.1 | 192.168.26.207 |
| W5500 静态 IP | 192.168.1.100 | 192.168.1.101 | 192.168.1.101 |
| W5500 MAC | DE:AD:BE:EF:FE:ED | DE:AD:BE:EF:FE:EC | DE:AD:BE:EF:FE:EC |

---

## 10. 注意事项与约束

1. **串口复用风险**：`climber`（115200）、`ganzi485`（临时 38400）共用 `Serial`（UART0）。在 `ganzi485` 发送指令前会切换波特率，若此时爬绳机正在发数据，可能导致双方数据错乱。建议后续使用独立 UART（如 UART1/UART2）隔离。

2. **头文件循环依赖**：`climber.h` ↔ `relay.h` 互相包含；`TCP.h` ↔ `relay.h` 也存在交叉引用。虽然 `#ifndef` 保护避免了编译错误，但增加了维护成本，建议通过前向声明或拆分接口层来解耦。

3. **看门狗喂狗位置**：`loop()` 中在 `loop_TCP()` 和 `checkTimeouts()` 之后各喂狗一次。若 `loop_TCP()` 内部阻塞超过 5 秒（如 `delay` 累积），将触发硬件复位。当前代码中大部分延时已改为非阻塞的 `millis()` 判断。

4. **编码器中断安全**：`encoder.cpp` 使用 `portMUX_TYPE` 自旋锁保护 64 位变量（`currentCount`、`speedPulse`）。在中断回调（`onTimer`）中使用 `portENTER_CRITICAL_ISR`，在主循环中使用 `portENTER_CRITICAL`，符合 ESP32 双核/中断并发安全规范。

5. **W5500 未启用**：`main.cpp` 中 `W5500_loop()` 被注释，`W5500_setup()` 虽被调用但备用通道未参与主循环调度。若需启用，取消注释并在 `loop()` 中合理分配执行时间，避免影响 TCP 状态上报实时性。

6. **TCP 状态上报频率**：当前为 100 ms（`HEARTBEAT_INTERVAL = 100`）。在高频场景下注意网络带宽与 ESP32 WiFi 栈负载。

7. **Climber 超时保护**：`relay.cpp` 中 `TIMEOUT_DURATION_Climber = 8000`（8 秒）。若爬绳机持续运行超过 8 秒，将自动断电并 `setspeed(0)`，防止电机过热或机械卡死。

---

> **文档版本**：v1.0  
> **生成日期**：2026-07-24  
> **对应代码分支/提交**：基于当前工作目录最新文件状态
