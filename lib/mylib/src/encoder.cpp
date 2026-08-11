#include <encoder.h>
#include <serial_ports.h>


// 定义编码器引脚
#define ENCODER_PIN_A 3
#define ENCODER_PIN_B 8

ESP32Encoder encoder;

// 【关键1】定义自旋锁 (Spinlock)
// 因为 ESP32 是 32 位 MCU，而 int64_t 是 64 位。
// 如果在中断中写 64 位变量，在主循环中读，极易发生“数据撕裂”（读到一半新一半旧的脏数据）。
// 必须使用自旋锁来保护 64 位变量的并发读写。
portMUX_TYPE encoderMux = portMUX_INITIALIZER_UNLOCKED;

// 使用 volatile 修饰，告诉编译器这些变量会在中断中被修改，不要做缓存优化
volatile int64_t currentCount = 0;   // 编码器累计脉冲总数（四倍频后的计数值）
volatile int64_t speedPulse = 0;     // 每 100ms 脉冲变化量（即速度）
volatile bool newDataReady = false;  // 数据更新标志位：定时器中断置位，主循环清零
int64_t printCount, printSpeed;      // 主循环安全拷贝后的变量，用于串口打印或 TCP 上报

// 【关键2】定时器中断回调函数 (ISR)
// 注意：必须加上 ARDUINO_ISR_ATTR (或 IRAM_ATTR)，将其放入高速 RAM 中执行，
// 防止在 Flash 等待状态时中断无法响应。
void ARDUINO_ISR_ATTR onTimer(void* arg) {
    // 1. 读取当前编码器原始计数值（四倍频后的绝对值）
    int64_t rawCount = encoder.getCount(); 
    
    // 2. 进入临界区 (关中断/加锁)，保护 64 位变量读写
    portENTER_CRITICAL_ISR(&encoderMux);
    
    // 计算速度：当前值减去上一次的值，得到这 100ms 内的脉冲增量
    speedPulse = rawCount - currentCount;
    // 更新累计值
    currentCount = rawCount;
    // 置位标志，通知主循环有新数据可以读取了
    newDataReady = true;
    
    // 3. 退出临界区 (开中断/解锁)
    portEXIT_CRITICAL_ISR(&encoderMux);
}

/**
 * @brief 编码器与硬件定时器初始化
 * 
 * 配置步骤：
 * 1. 初始化 Serial（调试用）；
 * 2. 配置编码器 A/B 相引脚为输入上拉；
 * 3. 使用 attachFullQuad() 启用硬件正交四倍频解码；
 * 4. 创建 esp_timer 周期性定时器，每 100ms 触发一次 onTimer ISR；
 * 5. 在 ISR 中利用自旋锁安全地更新 64 位脉冲变量。
 * 
 * 设计要点：
 * - 编码器计数使用硬件 PCNT 模块，不占用 CPU 轮询资源；
 * - 速度计算放在定时器中断中，保证时间基准精确；
 * - 主循环仅做数据拷贝与上报，严禁在中断中执行耗时操作（如串口打印）。
 */
void encoder_setup() {
    DEBUG_SERIAL.begin(DEBUG_BAUD_RATE);
    
    unsigned long startWait = millis();
    while (!DEBUG_SERIAL && (millis() - startWait < 3000)) {
        delay(10);
    }
    //Serial.println("ESP32-S3 Hardware Timer Encoder Test Started!");

    // 配置编码器引脚：内部上拉，防止浮空导致误计数
    pinMode(ENCODER_PIN_A, INPUT_PULLUP);
    pinMode(ENCODER_PIN_B, INPUT_PULLUP);
    
    // 附加编码器到指定引脚，启用四倍频模式（分辨率最高）
    encoder.attachFullQuad(ENCODER_PIN_A, ENCODER_PIN_B);
    encoder.clearCount();  // 清零计数器

    // 【关键3】配置并启动高精度硬件定时器 (esp_timer)
    const esp_timer_create_args_t timer_args = {
        .callback = &onTimer,       // 绑定的中断回调函数
        .arg = NULL,                // 传递给回调函数的参数（此处无需）
        .dispatch_method = ESP_TIMER_TASK,
        .name = "EncoderTimer"      // 定时器名称，方便调试时识别
    };
    
    esp_timer_handle_t myTimer;
    // 创建定时器
    esp_timer_create(&timer_args, &myTimer);
    // 启动周期性定时器，参数单位是 微秒 (us)。100,000 us = 100 ms
    esp_timer_start_periodic(myTimer, 100000); //100ms
    
    //Serial.println("Timer started: Trigger every 1.000 second.");
}

/**
 * @brief 编码器主循环处理函数（非阻塞）
 * 
 * 功能：检查 newDataReady 标志，若中断中有新数据，则进入临界区安全拷贝到局部变量，
 * 然后清除标志位。所有耗时操作（如串口打印、TCP 上报）必须在临界区外执行。
 * 
 * 重要约束：
 * - 本函数内严禁使用 delay()；
 * - 临界区代码必须尽可能短，只包含变量拷贝和标志位操作。
 */
void encoder_loop() {
    // 主循环只负责“检查标志位”和“打印”，绝不阻塞
    if (newDataReady) {
        
        
        // 进入临界区，安全地拷贝数据到局部变量
        portENTER_CRITICAL(&encoderMux);
        printCount = currentCount;
        printSpeed = speedPulse;
        newDataReady = false; // 清除标志位，表示数据已取走
        portEXIT_CRITICAL(&encoderMux);

        // 在临界区外进行耗时的串口打印（当前已注释，实际数据由 TCP 模块读取并上报）
        //Serial.printf("当前总脉冲: %lld | 每秒脉冲变化(速度): %lld\n", printCount, printSpeed);
    }
    
    // 【注意】：这里不要使用 delay()！
    // 如果必须延时，请使用 millis() 非阻塞延时，或者让 loop 空转。
    // delay(10); // 建议注释掉，保证主循环能瞬间响应中断标志位
}
