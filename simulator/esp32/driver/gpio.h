// Simulator stand-in for the ESP32's pins and timers: no buzzer on a computer
// (browsers play the sound themselves).
#pragma once
#include <stdint.h>
typedef enum { GPIO_NUM_0 = 0, GPIO_NUM_MAX = 40 } gpio_num_t;
typedef struct hw_timer_s hw_timer_t;
inline int gpio_set_level(gpio_num_t, uint32_t) { return 0; }
inline hw_timer_t* timerBegin(uint32_t) { return nullptr; }
inline void timerAttachInterrupt(hw_timer_t*, void (*)(void)) {}
inline void timerAlarm(hw_timer_t*, uint64_t, bool, uint64_t) {}
