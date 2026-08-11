#ifndef ENCODER_H
#define ENCODER_H



#include <Arduino.h>
#include <ESP32Encoder.h>
#include "esp_timer.h"  // 引入 ESP-IDF 的高精度定时器库

// 定义编码器引脚
#define ENCODER_PIN_A 3
#define ENCODER_PIN_B 8

extern ESP32Encoder encoder;

// 【关键1】定义自旋锁 (Spinlock)
// 因为 ESP32 是 32 位 MCU，而 int64_t 是 64 位。
// 如果在中断中写 64 位变量，在主循环中读，极易发生“数据撕裂”（读到一半新一半旧的脏数据）。
// 必须使用自旋锁来保护 64 位变量的并发读写。
extern portMUX_TYPE encoderMux ;

// 使用 volatile 修饰，告诉编译器这些变量会在中断中被修改，不要做缓存优化
extern volatile int64_t currentCount ;
extern volatile int64_t speedPulse ;   // 每秒脉冲变化量 (速度)
extern volatile bool newDataReady ; // 数据更新标志位
extern int64_t printCount, printSpeed;
void encoder_setup();
void encoder_loop();

#endif