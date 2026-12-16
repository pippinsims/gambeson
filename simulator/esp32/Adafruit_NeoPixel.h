// Simulator stand-in for the LED strip: there's no strip, so nothing is shown.
// (For testing, GAMBESON_LED_FILE names a file each show() writes the colors to.)
#pragma once
#include "Arduino.h"
typedef uint16_t neoPixelType;
#define NEO_GRB ((1 << 6) | (1 << 4) | (0 << 2) | (2))
#define NEO_KHZ800 0x0000
class Adafruit_NeoPixel {
public:
    Adafruit_NeoPixel(uint16_t n, int16_t pin = 6, neoPixelType type = NEO_GRB + NEO_KHZ800) : count(n) { (void)pin; (void)type; }
    uint16_t count;
    void begin() {}
    void show() {
        const char* path = getenv("GAMBESON_LED_FILE");
        if (!path) return;
        FILE* f = fopen(path, "w");
        if (!f) return;
        for (int i = 0; i < count && i < 256; i++) fprintf(f, "%06x ", (unsigned)pixels[i]);
        fprintf(f, "\n");
        fclose(f);
    }
    void setPixelColor(uint16_t n, uint32_t c) { if (n < 256) pixels[n] = c; }
    uint32_t pixels[256] = {};
    void setBrightness(uint8_t b) { (void)b; }
};
