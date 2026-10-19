# S3code

ESP32-S3 爬绳机与双推杆控制固件。完整协议见 [TCP_PROTOCOL.md](TCP_PROTOCOL.md)。

## 批量烧录与USB配置

所有PCB使用同一份固件，无需逐台修改源码。以太网MAC通过ESP32芯片工厂标识派生（ESP_MAC_ETH），不同芯片使用不同地址，同一芯片重启不变。

1. 编译一次：

```powershell
pio run
```

2. 每台接USB，选择对应端口烧录已编译固件（COM5仅为示例）：

```powershell
pio run -t nobuild -t upload --upload-port COM5
```

3. 打开原生USB CDC串口（115200，发送末尾加LF或CRLF），不要连接推杆1占用的UART0。发送配置：

```json
{"usb_config":"set","id":1,"ip":"192.168.1.100"}
```

第二台示例：

```json
{"usb_config":"set","id":2,"ip":"192.168.1.101"}
```

4. 确认收到 `usb_config:saved` 后，确保设备静止，手动按复位键或断电重启。保存不会立即改变运行中的ID/IP，也不会自动重启。
5. 查询核对（启动日志错过也可随时查询）：

```json
{"usb_config":"get"}
```

响应包含 active_id / active_ip（当前运行）、saved_id / saved_ip（已保存）、mac、configured、storage_ready、restart_required。

- ID范围1..65535；本机IP限定192.168.1.2..254，禁止使用服务器地址.119/.121。网关固定192.168.1.1，子网255.255.255.0。其他网段暂不支持。
- 每台分配不同ID和未占用IP；固件不能自动检测其他设备的地址冲突。服务器地址仍共用.121和.119。
- 配置保存在NVS，普通固件升级保留；整片擦除或覆盖NVS会丢失。
- 首次升级到此版本的旧板也需配置。未配置或配置无效时，不启动网络和电机任务，只接受USB配置。配置后第一次重启会恢复正常启动行为，包括推杆2原有回零动作。
- USB配置命令不通过TCP接收；其他调试日志可能与配置响应同时出现。
- WiFi连接参数仍由原DEVICE_PROFILE配置决定；USB设置的ID用于WiFi和W5500注册/上报，IP只用于W5500。

## 接线与启动

| 设备 | 串口 | TX | RX | 波特率 |
|---|---|---|---|---|
| 爬绳机 | UART1 | GPIO17 | GPIO18 | 115200 |
| 推杆1 | UART0 | GPIO43 | GPIO44 | 38400 |
| 推杆2 | UART2 | GPIO15 | GPIO16 | 38400 |

串口格式均为8N1。每根推杆分别通过独立RS485收发器连接1拖1控制器。USB CDC用于调试。UART0启动/下载输出是否造成误动作需实机验证。

**推杆1上电只查询，不自动运动；推杆2保留上电目标0 cm行为。** 首次测试应空载并留出运动空间；共同支撑机构时不要直接测试不同高度目标。固件没有高度差限制或故障联停。

## TCP 测试方法

PCB是TCP客户端。上位机在 `192.168.1.121:8888` 或 `192.168.1.119:8888` 启动TCP服务器，等待PCB连接，再向该连接发送指令。两个服务器同优先级，避免同时发送冲突指令。

每条消息为一个顶层JSON对象，末尾必须发送真实换行符LF（`\n`），不是字面字符反斜杠+n。以下每行可单独发送。不要添加 `type` / `cmd` 包装。

`{"status":"ok"}` 只表示入队成功，不表示参数有效或运动成功。观察状态中的 `cmd.ganzi1_status`、`cmd.ganzi2_status`（connected、distance、error）以及 `cmd.climber_status`。

## 可直接发送的测试指令

### 不运动：查询两根推杆位置

```json
{"ganzi1_distance":-3,"ganzi2_distance":-3}
```

查询两根推杆故障：

```json
{"ganzi1_distance":-4,"ganzi2_distance":-4}
```

### 单根推杆

推杆1到5 cm，推杆2保持原目标：

```json
{"ganzi1_distance":5}
```

推杆2到10 cm，推杆1保持原目标：

```json
{"ganzi2_distance":10}
```

### 同一对象控制两根推杆

以下是绝对位置（cm），不是增加的距离；按实际安全行程调整：

```json
{"ganzi1_distance":20,"ganzi2_distance":35}
```

### 同一对象控制爬绳机和两根推杆

爬绳机速度20%，推杆1到5 cm，推杆2到5 cm：

```json
{"setspeed":20,"ganzi1_distance":5,"ganzi2_distance":5}
```

也支持原命名格式：

```json
{"climber_cmd":"setspeed","value":20,"ganzi1_distance":5,"ganzi2_distance":5}
```

同一对象中的指令依次下发，不保证三个设备硬件级同步动作或全部成功。未提供的字段不执行。爬绳机保留5秒控制超时停止逻辑；推杆目标会继续重试，不能依赖TCP断线停止推杆。

### 停止

只停止推杆1或推杆2：

```json
{"ganzi1_distance":-1}
{"ganzi2_distance":-1}
```

同一对象停止两根推杆：

```json
{"ganzi1_distance":-1,"ganzi2_distance":-1}
```

停止爬绳机串口运动并释放其继电器，同时停止两根推杆：

```json
{"setspeed":0,"ganzi1_distance":-1,"ganzi2_distance":-1}
```

网络停止不代替硬件急停。

### 复位（可能引起运动，确认安全后发送）

```json
{"ganzi1_distance":-2}
{"ganzi2_distance":-2}
```

## 参数与兼容规则

- `ganzi1_distance` / `ganzi2_distance` 必须为整数：0..50是目标位置cm，超过50截到50；-1停止、-2复位、-3查位置、-4查故障；其他负数不执行。
- 旧格式仍支持 `{"ganzi_id":1,"ganzi_distance":20}` 和 `{"ganzi_id":2,"ganzi_distance":35}`。
- 旧格式不带 `ganzi_id` 时只控制推杆2；显式编号必须是整数1或2。
- 同一对象混用新旧格式时，每根推杆的新字段优先，避免重复下发。新字段存在但类型错误（如null、字符串）时，该根不执行，也不回退旧值；不影响另一根的有效新字段。
- 旧状态 `cmd.ganzi_status` 保留为推杆2的别名。

## 编译与验证

```powershell
pio run
```

当前设备配置由 `platformio.ini` 的 `DEVICE_PROFILE_*` 决定。编译不等于实机验证。驱动模拟测试见 [test/ganzi_native/README.md](test/ganzi_native/README.md)。

## 推杆到位容差

两根推杆均采用 **±2 cm** 到位容差（包含边界）。首次收到容差内的位置反馈后，锁定为已到位，不再自动重发该目标；后续位置波动或漂移不会触发重新追踪。收到新的非负目标命令（包括重复发送相同目标）会重新启动判断并发送目标，因此上位机不要周期性重复下发已完成的目标。停止和复位会取消目标。

这只控制PCB的目标重发，不会在容差内主动发送停止命令，也不会修改1拖1控制器内部定位参数。若只发送一次目标仍震荡，需要排查控制器内部控制参数。该行为不提供持续位置保持。
