// Simulator stand-in for the ESP32 Arduino core: just what the sketch uses.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <cmath>
#include <algorithm>
using std::abs;

#define LOW 0x0
#define HIGH 0x1
#define INPUT_PULLUP 0x05
#define OUTPUT 0x03
#define IRAM_ATTR
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))

unsigned long millis();
void delay(uint32_t ms);
long random(long howbig);
long random(long howsmall, long howbig);
void pinMode(uint8_t pin, uint8_t mode);
int digitalRead(uint8_t pin);
void tone(uint8_t pin, unsigned int frequency, unsigned long duration = 0);
void noTone(uint8_t pin);

class Print {
public:
    virtual ~Print() {}
    virtual size_t write(uint8_t c) = 0;
    virtual size_t write(const uint8_t* buffer, size_t size) = 0;
    size_t print(const char* s) { return write((const uint8_t*)s, strlen(s)); }
    size_t printf(const char* format, ...);
};

class Stream : public Print {
public:
    virtual int available() = 0;
    virtual int read() = 0;
};

class String {
    char buf[64];
public:
    String(const char* s = "") { snprintf(buf, sizeof buf, "%s", s); }
    const char* c_str() const { return buf; }
};

class HardwareSerial : public Stream {
public:
    void begin(unsigned long baud);
    size_t write(uint8_t c) override;
    size_t write(const uint8_t* b, size_t n) override;
    int available() override { return 0; }
    int read() override { return -1; }
};
extern HardwareSerial Serial;
