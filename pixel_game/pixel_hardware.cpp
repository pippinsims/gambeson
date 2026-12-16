// The device itself: LED screen, buttons, and buzzer.

#include <Adafruit_NeoPixel.h>
#include <driver/gpio.h>
#include "pixel_hardware.h"

static Adafruit_NeoPixel strip(CELL_SIZE, LED_PIN, NEO_GRB + NEO_KHZ800);

static bool held[NUM_BUTTONS], lastReading[NUM_BUTTONS];
static unsigned long lastChange[NUM_BUTTONS];

static int buzzer = 0;                    // what the buzzer is doing now
static hw_timer_t* noiseTimer = nullptr;
static volatile bool noiseOn = false;
static volatile uint32_t noiseBits = 0xACE1u;

// Sets the buzzer pin randomly high or low every NOISE_RATE_US
static void IRAM_ATTR onNoiseTimer()
{
    if(!noiseOn) return;
    noiseBits ^= noiseBits << 13;
    noiseBits ^= noiseBits >> 17;
    noiseBits ^= noiseBits << 5;
    gpio_set_level((gpio_num_t)BUZZER_PIN, noiseBits & 1);
}

void hardwareSetup()
{
    for (int i = 0; i < NUM_BUTTONS; i++) pinMode(BUTTON_PINS[i], INPUT_PULLUP);
    pinMode(BUZZER_PIN, OUTPUT);
    noiseTimer = timerBegin(1000000);
    timerAttachInterrupt(noiseTimer, &onNoiseTimer);
    timerAlarm(noiseTimer, NOISE_RATE_US, true, 0);
    strip.begin();
    strip.setBrightness(BRIGHTNESS);
    strip.show();
}

// A press reads LOW (the buttons pull the pin to ground). It counts once it's held steady
// for DEBOUNCE_MS.
static void readButton(int i, unsigned long now, void (*onChange)(int button, bool down))
{
    bool reading = digitalRead(BUTTON_PINS[i]) == LOW;
    if(reading != lastReading[i]) lastChange[i] = now;
    lastReading[i] = reading;
    if(now - lastChange[i] <= DEBOUNCE_MS || reading == held[i]) return;
    held[i] = reading;
    onChange(i, reading);
}

void readButtons(void (*onChange)(int button, bool down))
{
    unsigned long now = millis();
    for (int i = 0; i < NUM_BUTTONS; i++) readButton(i, now, onChange);
}

// Where (x, y) is on the LED strip: one chain, snaking row by row, with the screen
// mounted rotated 180 degrees
static int XY(int x, int y)
{
    x = WIDTH - 1 - x;
    y = HEIGHT - 1 - y;
    return y % 2 == 1 ? y * WIDTH + x : y * WIDTH + (WIDTH - 1 - x);
}

void showPixels(const uint32_t pixels[CELL_SIZE])
{
    for (int y = 0; y < HEIGHT; y++) for (int x = 0; x < WIDTH; x++) strip.setPixelColor(XY(x, y), pixels[y * WIDTH + x]);
    strip.show();
}

static void stopNoise()
{
    noiseOn = false;
    gpio_set_level((gpio_num_t)BUZZER_PIN, 0);
}

// delay(1) lets tone() fully release the pin first
static void startNoise()
{
    delay(1);
    pinMode(BUZZER_PIN, OUTPUT);
    noiseOn = true;
}

void setBuzzer(int sound)
{
    if(sound == buzzer) return;
    buzzer = sound;
    if(noiseOn) stopNoise();
    noTone(BUZZER_PIN);
    if(sound == NOISE) startNoise();
    else if(sound > 0) tone(BUZZER_PIN, sound);
}
