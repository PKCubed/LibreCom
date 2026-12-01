#pragma once

#include <Arduino.h>

// OLED UI: pages, per-second history graphs, button actions.
namespace ui {

void begin();
void bootMessage(const char *msg);

// Call often from loop(). Rolls history once a second, redraws at 10 Hz.
void tick(uint32_t now);

void nextPage();  // Button 1
void action();    // Button 2: depends on the current page

// Display sleep, to check whether OLED/I2C activity raises the noise floor.
void toggleSleep();
bool wake();  // returns true if the display was asleep

// Latest one-second loss %, NAN if no packets were expected (for serial log).
float lastIntervalLoss();

}  // namespace ui
