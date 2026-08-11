#include <servo.h>

/**
 * @brief 舵机控制初始化与指令下发
 * 
 * 当前状态：预留模块，main.cpp 中未调用 servo_setup()。
 * 
 * 功能说明：
 * 通过 UART1 向舵机驱动板发送预定义的指令序列，完成握手与动作触发。
 * UART1 引脚：RX=18, TX=17，波特率 115200。
 * 
 * 指令发送顺序：
 * 1. PING       - 检测舵机驱动板是否在线
 * 2. 设置模式   - 配置舵机工作模式
 * 3. 动作指令1  - 执行预设动作1
 * 4. 动作指令2  - 执行预设动作2
 * 
 * 每条指令发送后调用 flush() 确保数据完整发出，并延时 1 秒等待执行。
 * 
 * 如需启用，请在 main.cpp 的 setup() 中调用 servo_setup()，
 * 并确认 UART1 引脚未与其他外设冲突。
 */
void servo_setup()
{
    // 初始化 UART1：波特率 115200，8 数据位，无校验，1 停止位
    Serial1.begin(115200, SERIAL_8N1, U1_RX_PIN, U1_TX_PIN);

      // --- 发送第1条: PING ---
      // 用途：检测舵机驱动板通信是否正常
  Serial1.write(cmd_ping, sizeof(cmd_ping));
  Serial1.flush(); // 等待发送完毕
  Serial.println("Sent: PING");
  delay(1000);

  // --- 发送第2条: 设置模式 ---
  // 用途：配置舵机运行参数（如速度、扭矩模式等，具体取决于驱动板协议）
  Serial1.write(cmd_mode, sizeof(cmd_mode));
  Serial1.flush();
  Serial.println("Sent: Set Mode");
  delay(1000);

  // --- 发送第3条: 动作1 ---
  // 用途：触发预设动作序列 1
  Serial1.write(cmd_action1, sizeof(cmd_action1));
  Serial1.flush();
  Serial.println("Sent: Action 1");
  delay(1000); // 等待动作执行

  // --- 发送第4条: 动作2 ---
  // 用途：触发预设动作序列 2
  Serial1.write(cmd_action2, sizeof(cmd_action2));
  Serial1.flush();
  Serial.println("Sent: Action 2");
  delay(1000);

}
