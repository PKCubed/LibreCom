#pragma once

#include <Arduino.h>
#include <Wire.h>

// TLV320AIC3204 driver for the companion board.
//
// Clocking: 24.576 MHz oscillator on MCLK, no PLL. The codec is I2S master
// (drives BCLK and WCLK), the ESP32 is slave.
//   DAC: 24.576M / NDAC 2 / MDAC 3 / DOSR 512  = 8 kHz
//   ADC: 24.576M / NADC 2 / MADC 12 / AOSR 128 = 8 kHz
//   BCLK = DAC_MOD_CLK (4.096 MHz) / 16 = 256 kHz = 32 x fs (16-bit stereo)
//
// Analog: mic on IN1_L (single-ended, MICBIAS 2.5 V), headphones on HPL/HPR.
namespace codec {

// Returns false if the codec does not ACK on I2C.
bool begin(TwoWire &wire, int resetPin);

// Debug: mic -> HPL directly in the analog domain (no I2S/DAC involved).
void setAnalogBypass(bool on);

// Left MICPGA gain, 0..47.5 dB in 0.5 dB steps.
void setMicGain(float db);

// Debug: print power/status flags and key registers to Serial.
void dumpStatus();

}  // namespace codec
