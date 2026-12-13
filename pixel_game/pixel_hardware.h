// The device itself: LED screen, buttons, and buzzer.
#pragma once
#include "pixel_config.h"

void hardwareSetup();
void readButtons(void (*onChange)(int button, bool down));   // calls onChange for each debounced press or release
void showPixels(const uint32_t pixels[CELL_SIZE]);            // row by row, top-left first
void setBuzzer(int sound);                                    // 0 = off, NOISE = static, otherwise a tone in Hz
