// Simulator stand-in for the LED strip: there's no strip, so nothing is shown.
#pragma once
#include "Arduino.h"
typedef uint16_t neoPixelType;
#define NEO_GRB ((1 << 6) | (1 << 4) | (0 << 2) | (2))
#define NEO_KHZ800 0x0000
class Adafruit_NeoPixel {
public:
  Adafruit_NeoPixel(uint16_t n, int16_t pin = 6, neoPixelType type = NEO_GRB + NEO_KHZ800) { (void)n; (void)pin; (void)type; }
  void begin() {}
  void show() {}
  void setPixelColor(uint16_t n, uint32_t c) { (void)n; (void)c; }
  void setBrightness(uint8_t b) { (void)b; }
};
