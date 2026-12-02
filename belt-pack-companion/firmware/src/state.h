#pragma once

// State shared between the audio task, radio task and UI (loop).

#include <Arduino.h>

#include "config.h"

struct RadioProfile {
  const char *name;
  uint8_t sf;     // spreading factor
  float bwKhz;    // LoRa bandwidth
  uint8_t cr;     // coding rate denominator, 4/cr
  int opusBps;    // constant Opus bitrate
};

// Sensitivity is from Semtech's formula (NF 6 dB); airtime is per 80 ms packet.
static const RadioProfile RADIO_PROFILES[] = {
    {"6k", 8, 500.0f, 5, 6000},    // ~-121 dBm, ~62 ms on air
    {"12k", 7, 500.0f, 5, 12000},  // ~-118.5 dBm, ~56 ms
};
static constexpr uint8_t NUM_RADIO_PROFILES = sizeof(RADIO_PROFILES) / sizeof(RADIO_PROFILES[0]);

static const float RADIO_FREQS[] = {903.0f, 906.0f, 909.0f, 912.0f, 915.0f, 918.0f, 921.0f, 924.0f, 927.0f};
static constexpr uint8_t NUM_RADIO_FREQS = sizeof(RADIO_FREQS) / sizeof(RADIO_FREQS[0]);
static constexpr uint8_t DEFAULT_FREQ_IDX = 4;  // 915 MHz

// TX power steps. Turning power down on the bench is an easy way to find the
// RSSI at which packet loss starts, without walking anywhere.
static const int8_t TX_POWERS[] = {22, 20, 17, 14, 10, 6, 2, -2, -6, -9};
static constexpr uint8_t NUM_TX_POWERS = sizeof(TX_POWERS) / sizeof(TX_POWERS[0]);

// Spectrum scan: 64 bins of 0.4 MHz covering 902.2 - 927.4 MHz
static constexpr int SCAN_BINS = 64;
static constexpr float SCAN_START_MHZ = 902.2f;
static constexpr float SCAN_STEP_MHZ = 0.4f;

struct SharedState {
  bool radioOk = false;
  bool codecOk = false;

  volatile bool ptt = false;
  volatile bool loopback = false;
  volatile bool opusLoopback = false;
  volatile bool tone = false;

  // Radio profile currently applied, and a pending change request (-1 = none)
  volatile uint8_t profile = 0;
  volatile int8_t profileRequest = -1;
  volatile uint8_t freqIdx = DEFAULT_FREQ_IDX;
  volatile int8_t freqRequest = -1;
  volatile uint8_t powerIdx = 0;
  volatile int8_t powerRequest = -1;
  volatile bool statsResetRequest = false;

  // Running totals since last reset
  volatile uint32_t rxPackets = 0;
  volatile uint32_t rxLost = 0;
  volatile uint32_t rxBad = 0;
  volatile uint32_t txPackets = 0;
  volatile uint32_t txDropped = 0;
  volatile uint32_t underruns = 0;
  volatile uint32_t i2sWriteShort = 0;

  volatile float lastRssi = 0;      // dBm, average over the last good packet
  volatile float lastSnr = NAN;     // dB, LoRa SNR of the last good packet
  volatile float noiseFloor = NAN;  // dBm, mean channel power while nobody is transmitting
  volatile uint32_t lastRxMs = 0;

  volatile int16_t micPeak = 0;
  volatile int16_t rxPeak = 0;  // cleared by the UI each time it reads it
  volatile uint8_t opusBwForce = 0;  // index into OPUS_BW_FORCE (0 = auto)
  volatile uint8_t opusComplexity = OPUS_COMPLEXITY;  // 0..10, live-adjustable from serial
  volatile int opusBw = 0;           // bandwidth Opus actually coded the last frame with
  volatile uint32_t encUsMax = 0, decUsMax = 0;  // worst Opus frame times, cleared by the serial log

  // Spectrum scan (radio task fills these while scanActive is set)
  volatile bool scanActive = false;
  volatile bool scanPeakReset = false;
  float scanCur[SCAN_BINS];
  float scanPeak[SCAN_BINS];
  volatile uint32_t scanSweeps = 0;
};

// Per-interval accumulators, rolled into the history graphs once a second.
struct IntervalStats {
  uint32_t rx = 0, lost = 0, bad = 0;
  float rssiSum = 0, snrSum = 0;
  uint32_t rssiN = 0;
  float noiseSumMw = 0;  // averaged in linear power, not dB
  uint32_t noiseN = 0;
};

extern SharedState g;
extern IntervalStats gInterval;
extern portMUX_TYPE gIntervalLock;
