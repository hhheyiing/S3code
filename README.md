# S3code

> 新增手机热点配置与控制网页：见 [WEB_PORTAL.md](WEB_PORTAL.md)。Wi-Fi 名称、密码及服务器现从 NVS 读取，编译 profile 仅提供首次迁移默认值。

ESP32-S3 爬绳机与双推杆控制固件。完整协议见 [TCP_PROTOCOL.md](TCP_PROTOCOL.md)。

## 无DHCP的首次网络配置

**必须将192.168.1.200～219预留给未配置的新板，其他电脑、正式设备均不要使用。** 正式IP也应分配在池外。ARP探测不能发现断电设备，不能代替地址规划。

1. 管理电脑设为192.168.1.119/24，启动8888端口TCP服务器并放行防火墙。
2. 新板烧录同一份固件后接交换机。未保存配置时，按MAC选择池内候选地址，随机等待后发3次ARP探测，发现冲突换地址；全部尝试后等待约30秒再试。这个过程不依赖DHCP。
3. 成功后只连接.119，连接后及约每2秒发送device_config:get格式的报告。用mac区分设备，active_ip是临时地址，configured为false，active_id为0，不是正常工作状态。
4. 在对应连接发送正式配置（每条末尾加LF）：

~~~json
{"device_config":"set","id":3,"ip":"192.168.1.103","server_ip":"192.168.1.120"}
~~~

5. 检查saved响应和配置值，等待约2秒自动重启，进入正常双连接及设备控制模式。原推杆2启动回零行为仍然存在。

临时地址只在RAM中使用，不自动保存为正式IP。首次保存必须提供ID和正式本机IP，可省略server_ip以使用默认.121。无配置时不启动WiFi、电机串口或自动回零，继电器保持关闭，TCP运动命令返回provisioning_only。保存后仍保持配置模式，直到重启。

获得临时地址后继续监听ARP冲突；发现冲突会放弃地址并重新选取。断线恢复后重新探测。W5500缺失、地址池忙或.119不可达时仍可用USB配置。探测不能保证发现所有设备或对抗伪造ARP；仅适用于已预留地址池的可信局域网。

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

4. 配置前确保设备静止安全。收到 `usb_config:saved` 后，设备约2秒自动重启，新配置在重启后生效。
5. 查询核对（启动日志错过也可随时查询）：

```json
{"usb_config":"get"}
```

响应包含 active_id / active_ip（当前运行）、saved_id / saved_ip（已保存）、mac、configured、storage_ready、restart_required。

- ID范围1..65535；本机IP限定192.168.1.2..254，禁止使用备用服务器.119和当前配置的主服务器地址。网关固定192.168.1.1，子网255.255.255.0。其他网段暂不支持。
- 每台分配不同ID和未占用IP；固件不能自动检测其他设备的地址冲突。主服务器可通过 `server_ip` 配置，备用服务器固定为192.168.1.119。
- 配置保存在NVS，普通固件升级保留；整片擦除或覆盖NVS会丢失。
- 没有有效NVS配置的板需首次配置；已有旧版有效NVS配置会兼容加载。未配置或配置无效时进入首次配置模式：ARP探测预留地址池，只连接.119并接受配置，不启动电机任务；USB仍可用。配置后第一次重启会恢复正常启动行为，包括推杆2原有回零动作。
- USB格式不通过TCP接收；.119连接使用下文的device_config格式。其他调试日志可能与USB配置响应同时出现。
- WiFi连接参数仍由原DEVICE_PROFILE配置决定；USB设置的ID用于WiFi和W5500注册/上报，IP只用于W5500。

### 修改主服务器地址

已配置的板可单独发送（末尾加换行）：

```json
{"usb_config":"set","server_ip":"192.168.1.120"}
```

也可一次配置全部参数：

```json
{"usb_config":"set","id":1,"ip":"192.168.1.100","server_ip":"192.168.1.120"}
```

保存成功后约2秒自动重启生效。get响应新增 active_server_ip、saved_server_ip、backup_server_ip。
未提供的字段保留已保存值；首次保存正式配置仍需提供id和本机ip，主服务器默认192.168.1.121。
旧版NVS配置自动兼容加载，不丢失ID/IP，默认主服务器为.121。
主服务器限定192.168.1.2..254，不能等于本机IP或固定备用.119；端口仍为8888。本次只配置W5500服务器，WiFi服务器不变。
备用.119继续保持原有同优先级双连接，不是仅在主服务器掉线后连接。

## 接线与启动

| 设备 | 串口 | TX | RX | 波特率 |
|---|---|---|---|---|
| 爬绳机 | UART1 | GPIO17 | GPIO18 | 115200 |
| 推杆1 | UART0 | GPIO43 | GPIO44 | 38400 |
| 推杆2 | UART2 | GPIO15 | GPIO16 | 38400 |

串口格式均为8N1。每根推杆分别通过独立RS485收发器连接1拖1控制器。USB CDC用于调试。UART0启动/下载输出是否造成误动作需实机验证。

**推杆1上电只查询，不自动运动；推杆2保留上电目标0 cm行为。** 首次测试应空载并留出运动空间；共同支撑机构时不要直接测试不同高度目标。固件没有高度差限制或故障联停。

## TCP 测试方法

PCB是TCP客户端。上位机在配置的主服务器地址（默认 `192.168.1.121:8888`）或 `192.168.1.119:8888` 启动TCP服务器，等待PCB连接，再向该连接发送指令。两个服务器同优先级，避免同时发送冲突指令。

每条消息为一个顶层JSON对象，末尾必须发送真实换行符LF（`\n`），不是字面字符反斜杠+n。以下每行可单独发送。不要添加 `type` / `cmd` 包装。

`{"cmd":{"action":"status","value":"ok"}}\r\n` 只表示入队成功，不表示参数有效或运动成功。观察状态中的 `cmd.ganzi1_status`、`cmd.ganzi2_status`（connected、distance、error）以及 `cmd.climber_status`。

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

设备ID、W5500本机IP及主服务器IP由NVS配置决定；`platformio.ini` 中的 `DEVICE_PROFILE_*` 仍决定WiFi相关参数。编译不等于实机验证。

- 推杆及命令解析模拟测试：[test/ganzi_native/README.md](test/ganzi_native/README.md)。
- USB/TCP配置模拟测试：[test/config_native/README.md](test/config_native/README.md)。

## 推杆到位容差

两根推杆均采用 **±3 cm** 到位容差（包含边界）。首次收到容差内的位置反馈后，锁定为已到位，不再自动重发该目标；后续位置波动或漂移不会触发重新追踪。收到新的非负目标命令（包括重复发送相同目标）会重新启动判断并发送目标，因此上位机不要周期性重复下发已完成的目标。停止和复位会取消目标。

这只控制PCB的目标重发，不会在容差内主动发送停止命令，也不会修改1拖1控制器内部定位参数。若只发送一次目标仍震荡，需要排查控制器内部控制参数。该行为不提供持续位置保持。

## 通过固定管理服务器配置

### 连接与权限

PCB主动连接主服务器和固定备用/管理服务器 `192.168.1.119:8888`。两条连接均可控制设备，优先级相同；“备用”不表示主连接断开后才连接。

仅固定.119那条TCP会话允许 `device_config` 查询或修改配置，主服务器和WiFi会话返回 `forbidden`。上位机需要向目标PCB的已有连接发送，不是向PCB再建立TCP服务端连接。

首次未配置的板会尝试下文的预留地址池，自动连接.119配置；USB仍是恢复入口。本机IP冲突、配置错误或网络不通时，也需USB恢复。

### 查询配置

每条指令必须是单行JSON，末尾加真实换行LF：

```json
{"device_config":"get"}
```

响应示例（MAC为示例值）：

```json
{"device_config":"get","configured":true,"storage_ready":true,"active_id":3,"active_ip":"192.168.1.103","saved_id":3,"saved_ip":"192.168.1.103","active_server_ip":"192.168.1.121","saved_server_ip":"192.168.1.121","backup_server_ip":"192.168.1.119","restart_required":false,"mac":"24:6F:28:01:02:03"}
```

| 字段 | 含义 |
|---|---|
| active_id / active_ip / active_server_ip | 当前运行配置 |
| saved_id / saved_ip / saved_server_ip | NVS已保存配置，重启后使用 |
| backup_server_ip | 固定192.168.1.119，不可配置 |
| restart_required | 已保存配置是否与当前运行值不同 |
| configured | 当前启动是否加载了有效配置 |
| storage_ready | NVS是否成功打开 |
| mac | 芯片派生的以太网MAC，可用于区分设备 |

USB的get响应字段相同，但命令标识为 `usb_config`。

### 修改并保存

一次修改设备ID、本机IP和主服务器IP：

```json
{"device_config":"set","id":3,"ip":"192.168.1.103","server_ip":"192.168.1.120"}
```

只修改主服务器：

```json
{"device_config":"set","server_ip":"192.168.1.122"}
```

只修改设备ID或本机IP：

```json
{"device_config":"set","id":4}
{"device_config":"set","ip":"192.168.1.104"}
```

未提供的字段保留上次已保存值；连续多次set会累积修改。字段必须使用正确类型，id为整数，IP为字符串。地址限制与USB相同；任何一项校验失败都不保存本次修改。

成功后先返回一行：

```json
{"device_config":"saved","apply":"auto_restart","restart_in_ms":2000}
```

随后返回一行get格式的配置快照。此时active字段仍是原值，saved字段为新值；配置发生变化时restart_required为true。

1. 检查saved字段符合预期，并确保本机IP没有被其他设备占用。
2. 配置前先停止设备运动。成功保存后约2秒自动重启，USB/TCP连接会断开，等待重连。
3. 等待PCB重新连接.119，发送get，确认active与saved一致且restart_required为false。

**重启会恢复原有启动行为，包括推杆2目标0 cm。** 不要在机构运动或承载不安全时复位。

配置命令直接返回配置结果，不返回运动队列的 `{"cmd":{"action":"status","value":"ok"}}`。不要把配置和运动字段放在同一个对象中：带device_config的对象只走配置逻辑，运动字段不会执行。配置响应和周期状态包可能交错，上位机应逐行解析并按字段识别消息。

### 错误与安全边界

错误示例：

```json
{"device_config":"error","reason":"forbidden"}
```

| reason | 处理方法 |
|---|---|
| forbidden | 改为从固定.119的TCP连接发送 |
| invalid_command | 检查get/set操作、字段类型、IP格式；set至少提供一个配置字段 |
| invalid_id_or_ip | 检查ID范围、网段以及本机/主/备用地址冲突 |
| save_failed | NVS未就绪或写入失败；不要当作配置成功，改用USB检查 |

USB和TCP保存操作有互斥保护。当前没有密钥认证或TLS，仅按连接来源区分权限，必须使用可信隔离局域网，不应暴露到公网。

## 周期状态中的网络地址

WiFi 和 W5500 每条连接每 1 秒上报一次 `pcb_status`，报文以 `\r\n` 结束。周期消息的 `cmd` 内包含 `id`、`ip`、`server_ip`。以下为摘录，实际报文还包含爬绳机、推杆、编码器状态：

```json
{
  "type":"pcb_climber",
  "cmd":{
    "action":"pcb_status",
    "id":3,
    "ip":"192.168.1.103",
    "server_ip":"192.168.1.120"
  }
}
```

这些是当前生效的W5500配置值，即使消息经WiFi发送也不表示WiFi本机地址。保存后、重启前仍会上报旧值；待生效配置需通过get查询saved字段。注册消息仍按原协议发送，不包含新增地址字段。

## USB连接与烧录排障

原生USB使用ESP32-S3硬件USB Serial/JTAG，不是推杆1的UART0。部分串口助手打开端口时可能切换DTR/RTS，引发 `USB_UART_CHIP_RESET`；目前已验证可用的监视命令如下（COM18按实际端口替换）：

```powershell
pio device monitor --port COM18 --baud 115200 --dtr 0 --rts 0 --filter send_on_enter
```

输入JSON后按回车发送。启动日志错过无需重启，可直接发送 `{"usb_config":"get"}`。串口配置响应和调试日志共用USB，看到Ganzi位置日志属于正常输出。

- 烧录前按Ctrl+C退出监视器，关闭其他串口助手，避免端口占用。上述命令仅用于监视，不是烧录前置步骤。
- 烧录现有固件使用 `pio run -t nobuild -t upload --upload-port COM18`；修改代码后必须先重新编译。
- 端口打不开时，确认实际COM号和是否被其他程序占用。
- 烧录持续停在Connecting时，可按住BOOT，按一下RESET/EN，再松开BOOT进入下载模式；重新确认端口后烧录。
- 串口助手发送JSON时启用发送换行，关闭十六进制发送和自动重复发送。不要为了获取配置而重复发送运动目标。
- USB无法配置时先排查数据线、端口和复位日志；不建议通过禁止USB复位来绕过工具问题，以免影响自动下载。

## 看门狗检查与实机验收

任务看门狗超时5秒并启用panic复位。主循环、WiFi、W5500、爬绳机读取、推杆轮询和编码器任务分别注册，在完成各自循环后喂狗；不再只依靠主循环喂狗。注册/初始化错误会报错，不静默忽略。首次配置状态机由主循环执行，等待使用millis状态推进，不连续阻塞等待地址池。

ARP底层命令等待限制20ms、发包完成等待300ms；TCP连接尝试维持原300ms设置。第三方Ethernet库仍有内部阻塞循环，如果硬件异常造成长期卡住，应由任务看门狗检测。

编译与模拟测试不能证明硬件看门狗已实测正常。正式批量部署前请空载验证：多块无配置板同时上电、候选地址被占用、拔插网线、.119关闭再启动、保存后断电重启。观察是否持续稳定且USB可响应。看门狗故障注入需在断开动力并使用专用测试固件时进行，不在生产固件提供远程卡死指令；复位会恢复原启动动作，看门狗不能替代硬件急停。

## 配置成功自动重启（当前行为）

USB usb_config:set 和.119 TCP device_config:set 成功写入NVS后，返回 saved、apply:auto_restart、restart_in_ms:2000，随后约2秒自动重启。get查询、权限拒绝、参数错误和保存失败不会安排新的重启；已有重启计划不会被查询或错误取消。即使保存值未变化，也会自动重启。

重启等待期间不再执行运动队列，新运动命令返回restart_pending。正常运行模式下主循环尝试发送爬绳机和两路推杆停止指令并释放继电器；这不保证机械机构已停止，配置前仍须确保设备静止安全。保存确认会先交给USB/TCP发送，延迟不保证上位机实际收到；USB/TCP随后断开属于预期，重连后用get核对配置。配置快照增加restart_pending。

不要定时重复发送set；连续成功set会重新计时。首次配置建议一次提供完整ID/IP/server_ip。重启后仍会执行推杆2原有回零行为。
