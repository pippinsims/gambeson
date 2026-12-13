// The simulator builds the sketch in ../pixel_game exactly as it is, with
// stand-ins (in esp32/) for the ESP32's WiFi, LEDs, and buzzer.
#include "pixel_config.h"

#if !USE_HOTSPOT
#error "Set USE_HOTSPOT to 1 in pixel_game/pixel_config.h to play in the browser."
#endif

#include "pixel_game.ino"
