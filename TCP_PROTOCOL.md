# S3code TCP 通信协议

> 新增手机热点配置与控制网页：见 [WEB_PORTAL.md](WEB_PORTAL.md)。Wi-Fi 名称、密码及服务器现从 NVS 读取，编译 profile 仅提供首次迁移默认值。

## 双推杆独立控制（2026-10-19 更新）

以下规则优先于本文后续单推杆说明：

推荐使用顶层整数字段 `ganzi1_distance`、`ganzi2_distance`，可与爬绳机字段组合：

```json
{"setspeed":20,"ganzi1_distance":5,"ganzi2_distance":5}
```

未包含的字段不执行；同一对象依次下发，不保证硬件同步。新旧格式混用时，对应推杆的新字段优先（即使类型错误也不回退旧值），每根最多下发一次。新字段类型错误不影响另一根的有效新字段。完整测试步骤见 [README.md](README.md)。

- 推杆1：UART0，TX GPIO43 / RX GPIO44；推杆2：UART2，TX GPIO15 / RX GPIO16。
- 两路均为38400、8N1，分别经独立RS485收发器连接1拖1控制器，沿用原协议。
- 顶层增加整数字段 `ganzi_id`，只允许1或2；不填时兼容旧命令，控制推杆2。无效编号不执行推杆指令。
- `ganzi_distance`：0..50 cm，超过50截到50；-1停止、-2复位、-3查询位置、-4查询故障。
- 状态增加 `cmd.ganzi1_status` 和 `cmd.ganzi2_status`，字段均为 connected、distance、error。旧 `cmd.ganzi_status` 保留为推杆2的别名。
- 两路独立维护位置、故障、离线超时和目标重发。停止或复位一路不会清除另一路目标。
- 推杆1启动时只查询、不自动运动；推杆2保留原有启动目标0 cm行为。
- UART0可能在启动/下载时输出系统数据，接线后需验证控制器不会误动作；固件未实现双推杆高度差限制或故障联停。

每条命令末尾必须发送换行符：

```json
{"ganzi_id":1,"ganzi_distance":20}
{"ganzi_id":2,"ganzi_distance":35}
{"ganzi_id":1,"ganzi_distance":-1}
```

停止两根推杆可在同一对象中发送 `{"ganzi1_distance":-1,"ganzi2_distance":-1}`。TCP的 ok 回执仍仅表示入队成功，不表示动作成功。


本文档描述当前 `S3code` 固件实际实现的 TCP 通信方式，包括 WiFi、W5500 以太网、下行控制指令、上行状态消息、应答、超时保护和联调示例。

## USB设备身份配置

设备ID和W5500本机IP现从NVS读取，不再由左右设备宏固定。MAC使用芯片派生的以太网地址。首次使用需通过原生USB发送 `{"usb_config":"set","id":1,"ip":"192.168.1.100"}`，保存成功后约2秒自动重启。未配置时使用预留地址池连接.119，只允许配置、不启动电机。`{"usb_config":"get"}` 查询当前及保存值。后文配置表中的本机IP和ID仅为旧默认示例，以USB查询结果为准。详见 [README.md](README.md)。

## 1. 通信角色

S3code 在 WiFi 和 W5500 两条链路上都是 **TCP 客户端**，不是 TCP 服务端。

因此，上位机需要先启动 TCP 服务端并监听指定端口，然后等待 S3code 主动连接。

```text
上位机 TCP 服务端
        ^
        | TCP 长连接，端口 8888
        |
S3code TCP 客户端
   |-- WiFi
   `-- W5500 以太网
        |
        `-- Serial1 <-> climber 控制板
```

WiFi 和 W5500 可以同时建立连接。两条链路都会收到注册消息和周期状态消息，也都可以向同一个 S3code 下发控制指令。

为了避免控制冲突，实际系统应指定一条链路或一个上位机作为唯一控制源，不要从 WiFi 和 W5500 同时发送方向相反的控制指令。

## 2. 当前网络配置

TCP 服务端端口统一为 `8888`。

当前 `platformio.ini` 使用：

```ini
-DDEVICE_PROFILE_TEXT
```

因此当前编译配置如下：

| 链路 | S3code 地址 | TCP 服务端地址 | TCP 端口 | 设备 ID |
|---|---|---|---:|---:|
| WiFi | 由 WiFi 网络分配 | `192.168.2.48` | 8888 | 1 |
| W5500 | `192.168.1.101` | `192.168.1.121` | 8888 | 1 |

其他可选编译配置：

| 编译配置 | WiFi 服务端 | W5500 本机地址 | W5500 服务端 | 设备 ID |
|---|---|---|---|---:|
| `DEVICE_PROFILE_LEFT` | `192.168.4.1` | `192.168.1.100` | `192.168.1.121` | 2 |
| `DEVICE_PROFILE_RIGHT` | `192.168.4.1` | `192.168.1.101` | `192.168.1.121` | 1 |
| `DEVICE_PROFILE_TEXT` | `192.168.2.48` | `192.168.1.101` | `192.168.1.121` | 1 |

重连行为：

- WiFi TCP 连接失败后约每 5 秒重试。
- WiFi 断开后约每 6 秒尝试重新连接无线网络。
- W5500 TCP 连接失败或断开后约每 2 秒重试。
- 每次 TCP 重新连接成功后，S3code 都会重新发送设备注册消息。

## 3. TCP 报文边界

协议采用 **一行一个 JSON 对象** 的格式。

每条下行指令必须以换行符 `\n` 结束。推荐发送 `JSON + CRLF`，即 `\r\n`。

```text
{"climber_cmd":"setpower","value":70}\r\n
```

注意：

- 只发送 JSON 本体而不发送 `\n`，S3code 会一直等待，指令不会执行。
- S3code 忽略 `\r`，使用 `\n` 作为一条命令的结束标志。
- 一次 TCP 发送可以包含多条指令，但每条指令都必须各占一行。
- 一条下行消息最多 255 字节，不包含结尾 `\n`。
- 前后空白会被删除。
- TCP 是字节流，不能假设一次 `send()` 对应一次 `recv()`；上位机同样应按换行符拆分 S3code 的上行消息。

例如，一次发送三条命令：

```text
{"climber_cmd":"unlock"}\r\n
{"climber_cmd":"setpower","value":50}\r\n
{"ganzi_distance":20}\r\n
```

## 4. S3code 连接后发送的消息

### 4.1 设备注册消息

WiFi 或 W5500 的 TCP 连接建立成功后，S3code 首先发送：

```json
{"type":"pcb_climber","cmd":{"action":"setType","id":1}}
```

字段说明：

| 字段 | 类型 | 说明 |
|---|---|---|
| `type` | string | 固定为 `pcb_climber` |
| `cmd.action` | string | 注册消息固定为 `setType` |
| `cmd.id` | integer | 当前设备 ID，由编译配置决定 |

注册消息以 `\r\n` 结束。

### 4.2 周期状态消息

TCP 连接正常时，S3code 每 1000 ms（1 秒）发送一次状态，即约 1 Hz。WiFi 和 W5500 的每条连接均使用此周期，状态消息以 `\r\n` 结束。注册消息和命令应答仍立即发送，不受状态上报周期限制。

完整示例：

```json
{
  "type": "pcb_climber",
  "cmd": {
    "action": "pcb_status",
    "id": 1,
    "climber_status": {
      "connected": true,
      "speed": "0%",
      "pwm": 350,
      "pwm_max": 1000,
      "voltage": 39.62,
      "current": 8.41,
      "target_power": "70%",
      "actual_power": 333.20,
      "fault": "none",
      "status_now": "up"
    },
    "ganzi_status": {
      "connected": true,
      "distance": 20.0,
      "error": null
    },
    "pulsecount": 12540,
    "pulsespeed": 386
  }
}
```

实际在线传输为单行 JSON，并以 `\n` 结束。

#### climber_status 字段

| 字段 | 类型 | 单位/取值 | 说明 |
|---|---|---|---|
| `connected` | boolean | `true` / `false` | 5 秒内是否收到 climber 的合法 Serial1 状态或故障消息 |
| `speed` | string | `"-100%".."100%"` | 最近生效的 TCP `setspeed` 输入值；其他控制模式下为 `"0%"` |
| `pwm` | integer | 千分比 | climber 当前实际 PWM；正数为上升方向，负数为下降方向 |
| `pwm_max` | integer | 通常为 1000 | PWM 分母；例如 `pwm=500,pwm_max=1000` 表示 50% |
| `voltage` | number | V | climber 测得的母线电压 |
| `current` | number | A | climber 测得并滤波后的电流 |
| `target_power` | string | `"-100%".."100%"` | 最近生效的 TCP `setpower` 输入值；其他控制模式下为 `"0%"` |
| `actual_power` | number | W | climber 当前实际功率 |
| `fault` | string | 见下表 | climber 当前故障原因 |
| `status_now` | string | `up` / `down` / `stop` | S3code 当前记录的控制方向或停止状态 |

`speed` 和 `target_power` 是上位机下发给 S3code 的控制值，不是 climber 测量值：

- 收到 `{"climber_cmd":"setspeed","value":50}` 后，状态显示 `speed:"50%",target_power:"0%"`。
- 收到 `{"climber_cmd":"setpower","value":70}` 后，状态显示 `speed:"0%",target_power:"70%"`。
- 收到继电器指令、显式停止或发生 5 秒控制超时后，两者都显示 `"0%"`。
- `pwm` 和 `actual_power` 才是 climber 串口返回的实际运行数据。

`status_now` 是 S3code 的控制状态，不是根据实际 PWM 符号实时计算的。因此停止命令刚发出时可能出现：

```json
{
  "pwm": -10,
  "target_power": "0%",
  "status_now": "stop"
}
```

这表示停止命令已经发出，但 climber 正按照 PWM 下降斜率逐步减到 0，并非状态矛盾。

当前可能出现的 `fault` 值：

| fault | 含义 |
|---|---|
| `none` | 无故障 |
| `short_circuit_peak` | 瞬时大电流或硬短路保护 |
| `sustained_overcurrent` | 持续过流保护 |
| `overpower` | 持续超功率保护 |
| `adc_error` | ADC 采样故障 |
| `unknown` | S3code 尚未获得有效故障状态 |

当 `connected=false` 时，其他 climber 数值是最后一次成功接收的缓存值，不应当作实时数据使用。

#### ganzi_status 推杆状态字段

| 字段 | 类型 | 单位/取值 | 说明 |
|---|---|---|---|
| `connected` | boolean | `true` / `false` | 485 推杆控制器是否正常回复位置查询 |
| `distance` | number/null | cm | 推杆当前距离；无有效数据时为 `null` |
| `error` | string/null | 见下表 | 推杆故障；无故障、未知故障或离线时为 `null` |

`ganzi_status.error` 当前取值：

| error | 含义 |
|---|---|
| `null` | 无有效故障，或者设备离线 |
| `out_of_sync` | 不同步 |
| `overcurrent` | 过流 |

#### 编码器字段

| 字段 | 类型 | 说明 |
|---|---|---|
| `pulsecount` | integer | 编码器累计脉冲数 |
| `pulsespeed` | integer | 当前脉冲速度 |

## 5. S3code 接收的推荐控制指令

推荐统一使用 `climber_cmd` 字段。所有示例在 TCP 发送时都必须追加 `\n` 或 `\r\n`。

### 5.1 按占空比控制：setspeed

```json
{"climber_cmd":"setspeed","value":50}
```

| 参数 | 要求 | 含义 |
|---|---|---|
| `value` | 整数，`-100..100` | 有符号目标占空比百分比 |

示例：

```json
{"climber_cmd":"setspeed","value":50}
```

请求上升方向 50% 占空比。

```json
{"climber_cmd":"setspeed","value":-50}
```

请求下降方向。climber 固件会对下降输入乘以 0.8，因此 `-50` 对应约 -40% 目标占空比。

```json
{"climber_cmd":"setspeed","value":0}
```

请求停止。PWM 会按照 climber 的下降斜率逐渐降到 0，随后抱闸。

climber 的硬件安全上限为 95% PWM，所以即使发送 `100`，最终占空比也不会超过 95%。

### 5.2 按最大功率百分比控制：setpower

```json
{"climber_cmd":"setpower","value":70}
```

| 参数 | 要求 | 含义 |
|---|---|---|
| `value` | 整数，`-100..100` | 最大目标功率的有符号百分比 |

示例：

```json
{"climber_cmd":"setpower","value":70}
```

请求上升方向 70% 目标功率。

```json
{"climber_cmd":"setpower","value":-70}
```

请求下降方向，climber 会对下降请求按 0.8 缩放。

```json
{"climber_cmd":"setpower","value":0}
```

请求停止功率控制。

### 5.3 清除 climber 锁存故障：unlock

```json
{"climber_cmd":"unlock"}
```

S3code 会通过 Serial1 向 climber 发送 `unlock`。是否成功应通过后续状态中的 `fault` 判断。

climber 只会在满足自身恢复条件时解除可恢复故障。例如电流仍然过高时，发送 `unlock` 不会强制恢复输出；`adc_error` 需要复位。

### 5.4 主动查询 climber：check

```json
{"climber_cmd":"check"}
```

S3code 会立即通过 Serial1 发送一次 `check`。

通常不需要上位机主动发送，因为 S3code 在线状态下已经每秒自动查询一次 climber。

### 5.5 备用上升继电器：relay_up

```json
{"climber_cmd":"relay_up"}
```

行为：

- GPIO6 输出高电平。
- 上升继电器闭合，模拟上升按键按下。
- GPIO7 会先被置为低电平，防止两个方向继电器同时闭合。
- 如果 5 秒内没有再次收到继电器方向指令，GPIO6 自动恢复低电平。

### 5.6 备用下降继电器：relay_down

```json
{"climber_cmd":"relay_down"}
```

行为：

- GPIO7 输出高电平。
- 下降继电器闭合，模拟下降按键按下。
- GPIO6 会先被置为低电平。
- 如果 5 秒内没有再次收到继电器方向指令，GPIO7 自动恢复低电平。

### 5.7 释放备用继电器：relay_stop

```json
{"climber_cmd":"relay_stop"}
```

GPIO6 和 GPIO7 都立即变为低电平，两个继电器全部释放。

`relay_stop` 只负责释放模拟按键的继电器，不会额外向 climber 发送 `setspeed 0`。串口控制停止应显式发送：

```json
{"climber_cmd":"setspeed","value":0}
```

## 6. 其他当前可接收指令

以下格式是当前固件仍然支持的兼容或其他设备指令。新上位机控制 climber 时优先使用第 5 节的 `climber_cmd` 格式。

### 6.1 旧版 climber 串口控制格式

```json
{"setspeed":50}
```

```json
{"setpower":70}
```

```json
{"unlock":true}
```

```json
{"check":true}
```

`setspeed` 和 `setpower` 仍要求整数范围 `-100..100`。

### 6.2 旧版继电器格式

以下两种写法都可用：

```json
{"Climber":"up"}
```

```json
{"relay":"up"}
```

字符串可取：

- `up`：GPIO6 高电平，上升继电器吸合。
- `down`：GPIO7 高电平，下降继电器吸合。
- `stop`：GPIO6、GPIO7 都为低电平。

### 6.3 LED 控制

```json
{"LED":"on"}
```

```json
{"LED":"off"}
```

LED 使用 GPIO48。

### 6.4 485 推杆控制

推杆指令使用顶层字段 `ganzi_distance`，不放在 `climber_cmd` 中。

推杆串口硬件配置：

| 项目 | 配置 |
|---|---|
| 串口 | Serial2 |
| 波特率 | 38400 |
| 数据格式 | 8N1 |
| S3 RX | GPIO16 |
| S3 TX | GPIO15 |

#### 移动到目标位置

```json
{"ganzi_distance":20}
```

`ganzi_distance` 必须是整数，单位为 cm。正常目标范围为 `0..50` cm。

更多目标示例：

```json
{"ganzi_distance":0}
```

移动到 0 cm。

```json
{"ganzi_distance":35}
```

移动到 35 cm。

```json
{"ganzi_distance":50}
```

移动到最大允许位置 50 cm。

如果发送大于 50 的整数，S3code 会自动限制为 50 cm。例如：

```json
{"ganzi_distance":80}
```

实际执行目标仍为 50 cm。

#### 停止、复位和查询

| 数值 | 行为 |
|---:|---|
| `0..50` | 移动到指定目标距离，超过 50 会被限制为 50 cm |
| `-1` | 立即向推杆发送停止命令，并取消当前目标保持 |
| `-2` | 向推杆发送复位命令，并取消当前目标保持 |
| `-3` | 立即查询推杆位置，主要供固件内部使用 |
| `-4` | 立即查询推杆错误码，主要供固件内部使用 |

显式停止：

```json
{"ganzi_distance":-1}
```

复位：

```json
{"ganzi_distance":-2}
```

手动查询位置：

```json
{"ganzi_distance":-3}
```

手动查询故障码：

```json
{"ganzi_distance":-4}
```

其他负数不会产生推杆动作。

#### 自动查询、到位判断和目标重发

S3code 会自动管理推杆通信，上位机不需要周期发送 `-3` 和 `-4`：

1. 大约每 300 ms 查询一次推杆位置。
2. 位置回复后查询一次推杆错误码。
3. 单次查询回复等待时间为 80 ms。
4. 收到合法位置后，`ganzi_status.connected` 变为 `true`。
5. 连续 3 次位置查询超时后，`ganzi_status.connected` 变为 `false`。
6. 当前位置与目标位置相差不超过 2 cm 时认为到位。
7. 如果尚未到位，S3code 会在查询周期中自动重发目标位置。
8. 到位后锁定完成，后续位置偏离不会重新发送目标；只有收到新目标命令才重新判断，不再提供位置保持。

收到目标后不需要像 climber 的 `setspeed` 或 `setpower` 一样每秒刷新。推杆会持续执行并保持最后的目标，直到：

- 到达目标并保持在误差范围内；
- 收到新的 `ganzi_distance` 目标；
- 收到 `ganzi_distance:-1` 停止；
- 收到 `ganzi_distance:-2` 复位；
- S3code 重新启动。

安全注意：当前固件没有为推杆设置“5秒无网络指令自动停止”。TCP 断开不会取消已经激活的推杆目标。如果系统要求网络失联后推杆必须停止，需要另行增加推杆网络看门狗。

S3code 启动并成功初始化推杆 Serial2 后，会发送一次 `ganzi_distance=0` 的目标命令，因此推杆上电后的默认目标是 0 cm。

#### 推杆状态示例

在线、正在接近 35 cm：

```json
{
  "ganzi_status": {
    "connected": true,
    "distance": 28.4,
    "error": null
  }
}
```

到达目标附近：

```json
{
  "ganzi_status": {
    "connected": true,
    "distance": 34.8,
    "error": null
  }
}
```

目标是 35 cm 时，34.8 cm 与目标相差 0.2 cm，小于 2 cm 到位误差，因此认为已经到位。

推杆离线：

```json
{
  "ganzi_status": {
    "connected": false,
    "distance": null,
    "error": null
  }
}
```

推杆报告过流：

```json
{
  "ganzi_status": {
    "connected": true,
    "distance": 18.6,
    "error": "overcurrent"
  }
}
```

推杆报告不同步：

```json
{
  "ganzi_status": {
    "connected": true,
    "distance": 18.6,
    "error": "out_of_sync"
  }
}
```

不要在同一个 JSON 中同时放置多个相互冲突的 climber 控制字段。当前解析器会依次执行所有识别到的字段，最后执行的字段可能覆盖前面的控制结果。

错误示例：

```json
{"climber_cmd":"setspeed","value":50,"setspeed":-50}
```

## 7. 命令接收应答

S3code 收到一条以 `\n` 结束、长度合法且成功放入命令队列的消息后，会向发送该命令的 TCP 客户端回复：

```json
{"cmd":{"action":"status","value":"ok"}}
```

该消息同样以 `\r\n` 结束。

重要：`cmd.action=status`、`cmd.value=ok` 只表示原始消息已经进入 S3code 命令队列，不表示：

- JSON 一定能成功解析。
- 字段名称一定正确。
- 参数一定在有效范围内。
- Serial1 一定成功发送。
- climber 一定接受或执行了命令。

实际执行结果必须通过后续 `pcb_status` 中的 `status_now`、`target_power`、`pwm` 和 `fault` 判断。

命令队列已满时回复：

```json
{"status":"error","reason":"queue_full"}
```

单条消息超过接收缓冲区时回复：

```json
{"status":"error","reason":"command_too_long"}
```

无效 JSON、未知指令或参数越界当前不会产生专门的执行错误回复。它们可能先收到 `cmd.action=status`、`cmd.value=ok`，随后被业务解析器忽略。错误应答仍保留原有的 `status` 和 `reason` 格式。

## 8. 控制与通信超时

### 8.1 网络控制看门狗

非零 `setspeed` 或 `setpower` 是需要持续刷新的运动指令。

如果 5 秒内没有再次收到有效的非零串口运动控制指令，S3code 会自动：

1. 将 `status_now` 设为 `stop`。
2. 通过 Serial1 向 climber 发送 `setspeed 0`。
3. climber 按自身 PWM 下降斜率逐渐停止并抱闸。

建议上位机运行期间每 1 秒发送一次当前运动目标，不要只发送一次后长期不刷新。

例如，持续以 70% 目标功率运行时：

```text
t=0s   {"climber_cmd":"setpower","value":70}\r\n
t=1s   {"climber_cmd":"setpower","value":70}\r\n
t=2s   {"climber_cmd":"setpower","value":70}\r\n
t=3s   {"climber_cmd":"setpower","value":70}\r\n
...
```

正常停止：

```text
{"climber_cmd":"setpower","value":0}\r\n
```

如果 TCP 断开，上位机无法继续刷新运动指令，S3code 最迟约 5 秒后自动请求串口停止。

### 8.2 继电器吸合超时

GPIO6 或 GPIO7 吸合后，如果 5 秒内没有再次收到继电器方向指令，S3code 会自动将两个 GPIO 都置低。

如果需要保持模拟按键按下，上位机也应每 1 秒刷新一次：

```text
t=0s   {"climber_cmd":"relay_up"}\r\n
t=1s   {"climber_cmd":"relay_up"}\r\n
t=2s   {"climber_cmd":"relay_up"}\r\n
...
```

### 8.3 climber Serial1 连接判断

S3code 使用 Serial1 与 climber 通信：

| 项目 | 配置 |
|---|---|
| 波特率 | 115200 |
| 数据格式 | 8N1 |
| S3 RX | GPIO18 |
| S3 TX | GPIO17 |

在线时，S3code 每秒向 climber 发送一次 `check`。连续 5 秒收不到合法状态或故障消息后，网络状态中的 `connected` 变为 `false`。

离线后，S3code 不再每秒发送 `check`，而是在继电器未吸合时每 10 秒探测一次。这样可以避免 Serial1 只有接收方向损坏时，持续发送 `check` 导致 climber 一直保持串口优先，使模拟按键无法接管。

继电器吸合期间暂停离线探测。

## 9. 完整联调示例

以下示例中的 `[LF]` 表示实际发送一个字节 `0x0A`，不是发送四个可见字符。

### 9.1 建立连接并接收注册

上位机监听：

```text
0.0.0.0:8888
```

S3code 主动连接后发送：

```text
{"type":"pcb_climber","cmd":{"action":"setType","id":1}}[CR][LF]
```

随后开始每 1 秒（约 1 Hz）发送 `pcb_status`，以 `[CR][LF]` 结束。

### 9.2 解锁并按功率运行

上位机发送：

```text
{"climber_cmd":"unlock"}[LF]
```

S3code 回复：

```text
{"cmd":{"action":"status","value":"ok"}}[CR][LF]
```

确认后续状态中 `fault` 变为 `none`，再发送：

```text
{"climber_cmd":"setpower","value":70}[LF]
```

上位机每 1 秒重复发送该指令。状态可能逐步变化为：

```json
{
  "connected": true,
  "pwm": 120,
  "target_power": "70%",
  "actual_power": 180.5,
  "fault": "none",
  "status_now": "up"
}
```

由于 climber 有 PWM 斜率限制，`pwm` 不会在一帧内从 0 直接跳到目标值。

### 9.3 正常停止

```text
{"climber_cmd":"setpower","value":0}[LF]
```

停止过程中可能先收到：

```json
{
  "pwm": 80,
  "target_power": "0%",
  "status_now": "stop"
}
```

稍后变为：

```json
{
  "pwm": 0,
  "target_power": "0%",
  "status_now": "stop"
}
```

### 9.4 Serial1 失效后使用备用继电器

1. 观察网络状态中的 `connected` 变为 `false`。
2. 等待 climber 自身串口优先超时。
3. 每 1 秒发送一次继电器方向指令：

```text
{"climber_cmd":"relay_up"}[LF]
```

4. 需要停止时发送：

```text
{"climber_cmd":"relay_stop"}[LF]
```

即使上位机没有发送 `relay_stop`，停止刷新后最多 5 秒，S3code 也会自动释放继电器。

### 9.5 故障锁存与恢复

状态出现：

```json
{
  "connected": true,
  "fault": "sustained_overcurrent",
  "status_now": "stop"
}
```

先排除负载、刹车或功率回路故障，确认电流已经降到安全范围，再发送：

```text
{"climber_cmd":"unlock"}[LF]
```

不要仅根据 `{"cmd":{"action":"status","value":"ok"}}` 判断解锁成功，应等待状态中的 `fault` 返回 `none`。

### 9.6 推杆移动、到位和停止

移动到 25 cm：

```text
{"ganzi_distance":25}[LF]
```

S3code 回复命令入队：

```text
{"cmd":{"action":"status","value":"ok"}}[CR][LF]
```

上位机持续读取周期状态，观察：

```json
{
  "ganzi_status": {
    "connected": true,
    "distance": 17.3,
    "error": null
  }
}
```

随后距离逐渐接近 25 cm：

```json
{
  "ganzi_status": {
    "connected": true,
    "distance": 24.7,
    "error": null
  }
}
```

24.7 cm 与 25 cm 相差 0.3 cm，已经进入 ±2 cm 到位范围。当前 TCP 状态包没有单独的 `target_distance` 或 `reached` 字段，上位机需要保存自己发送的目标并根据 `distance` 计算是否到位。

运动过程中需要紧急停止推杆时发送：

```text
{"ganzi_distance":-1}[LF]
```

推杆故障后需要执行复位时发送：

```text
{"ganzi_distance":-2}[LF]
```

复位完成后，再发送新的 `0..50` cm 目标。

## 10. 上位机实现建议

上位机至少应实现以下逻辑：

1. 监听 TCP 端口 8888，并允许 S3code 断线重连。
2. 为每个 TCP 客户端维护独立的字节接收缓冲区。
3. 按 `\n` 拆分消息，再逐条解析 JSON。
4. 使用注册消息中的 `cmd.id` 识别设备。
5. 将 `pcb_status` 视为周期状态，而不是指令应答。
6. 运动期间每 1 秒刷新 `setspeed`、`setpower` 或继电器方向指令。
7. 发送停止后，继续观察 `pwm` 是否逐步回到 0。
8. `connected=false` 时不要使用缓存的电压、电流和功率做实时控制。
9. 收到非 `none` 故障时停止发送运行指令，并记录故障原因。
10. 所有下行 JSON 后必须追加 `\n`。

Python 服务端发送一条正确命令的核心示例：

```python
import json

command = {"climber_cmd": "setpower", "value": 70}
client_socket.sendall((json.dumps(command) + "\n").encode("utf-8"))
```

按行接收的核心示例：

```python
buffer = b""

while True:
    data = client_socket.recv(4096)
    if not data:
        break

    buffer += data
    while b"\n" in buffer:
        line, buffer = buffer.split(b"\n", 1)
        line = line.strip()
        if not line:
            continue
        message = json.loads(line.decode("utf-8"))
        print(message)
```

## 11. 常见问题

### 发送指令后没有动作，也没有 cmd.value=ok

首先检查发送数据末尾是否包含 `\n`。例如：

```text
{"climber_cmd":"setpower","value":70}
```

JSON 本体长度为 37 字节。如果发送工具显示 `SEND ASCII/37`，通常说明没有发送换行符，S3code 不会提交该命令。

追加 LF 后总发送长度应多 1 字节；追加 CRLF 后应多 2 字节。

### 收到 cmd.value=ok，但 climber 没有动作

依次检查：

- JSON 字段是否为 `climber_cmd`，不是旧的 `command`。
- `value` 是否为整数且在 `-100..100`。
- `climber_status.connected` 是否为 `true`。
- `fault` 是否为 `none`。
- 是否在小于 5 秒的周期内持续刷新运动指令。
- `target_power` 或 `status_now` 是否已经发生变化。

### 只发送一次 setpower，几秒后自动停止

这是预期安全行为。非零串口运动命令需要持续刷新，5 秒没有刷新会自动发送 `setspeed 0`。建议每秒刷新一次。

### status_now=stop，但 pwm 还不是 0

停止命令已经下达，climber 正在按照 PWM 下降速度限制减速。等待 PWM 逐渐回到 0。

### connected=false，但状态中仍有电压和电流

这些是最后一次有效串口状态的缓存值。`connected=false` 时不能认为它们仍然实时有效。

## 推杆到位容差

两根推杆均采用 **±2 cm** 到位容差（包含边界）。首次收到容差内的位置反馈后，锁定为已到位，不再自动重发该目标；后续位置波动或漂移不会触发重新追踪。收到新的非负目标命令（包括重复发送相同目标）会重新启动判断并发送目标，因此上位机不要周期性重复下发已完成的目标。停止和复位会取消目标。

这只控制PCB的目标重发，不会在容差内主动发送停止命令，也不会修改1拖1控制器内部定位参数。若只发送一次目标仍震荡，需要排查控制器内部控制参数。该行为不提供持续位置保持。

## USB主服务器配置

可通过USB发送 `{"usb_config":"set","server_ip":"192.168.1.120"}` 修改W5500主服务器，保存成功后约2秒自动重启生效。未提供的ID/IP保留。主服务器限制同一192.168.1.x网段且不能与本机或备用服务器冲突。备用192.168.1.119固定，端口8888，两条连接仍同优先级。旧配置兼容加载，默认主服务器.121；WiFi服务器不受影响。

## 通过固定管理服务器配置

仅在PCB连接192.168.1.119:8888的TCP会话上发送，每行JSON末尾加LF：


```json
{"device_config":"get"}
{"device_config":"set","id":3,"ip":"192.168.1.103","server_ip":"192.168.1.120"}
```

允许仅提供需要修改的字段。成功返回 device_config:saved 和当前/已保存配置，保存到NVS后约2秒自动重启生效，配置前应确保设备静止安全；成功响应包含apply:auto_restart和restart_in_ms:2000。重启可能触发原有推杆2回零。
其他TCP连接（主服务器、WiFi）收到配置命令会返回 forbidden；配置对象不会再作为运动命令执行。USB配置仍可使用，与TCP保存互斥。
当前周期状态包的 cmd 内新增 ip（本机W5500 IP）、server_ip（主服务器IP），均为当前生效值，不是待重启的保存值。查询响应另有MAC、active/saved配置及restart_required。
首次未配置、IP冲突或网络不通仍需USB恢复。备用.119固定且仍与主连接同优先级。
安全限制：本版本仅按固定连接区分权限，没有密钥认证或TLS，只适用于可信隔离局域网；不应暴露到公网。

## 无DHCP首次配置模式

未配置的新板使用预留192.168.1.200～219地址池，通过ARP探测和随机等待选取临时地址，只连接固定.119:8888，每1秒发送device_config:get格式报告（MAC、临时active_ip、configured:false、active_id:0）。仅允许配置，其他命令返回provisioning_only。正式配置保存成功后约2秒自动重启，USB入口保留。此规则替代前文“未配置不联网”的旧描述；地址池预留和实机验收步骤见README。
