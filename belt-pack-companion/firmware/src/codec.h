#pragma once

#include <Arduino.h>
#include <Wire.h>

// TLV320AIC3204 driver for the companion board.
//
// Clocking: 24.576 MHz oscillator on MCLK, no PLL. The codec is I2S master
// (drives BCLK and WCLK), the ESP32 is slave.
//   DAC: 24.576M / NDAC 2 / MDAC / DOSR = fs
//        (MDAC 3: DOSR 512 @ 8 kHz, 256 @ 16 kHz; MDAC 4: DOSR 128 @ 24k, 64 @ 48k)
//   ADC: 24.576M / NADC / MADC / AOSR 128 = fs
//        (NADC 2: MADC 12 @ 8k, 6 @ 16k, 4 @ 24k; NADC 1: MADC 4 @ 48k)
//   BCLK = DAC_MOD_CLK / N = 32 x fs (16-bit stereo)
// fs is AUDIO_SAMPLE_RATE in config.h.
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
