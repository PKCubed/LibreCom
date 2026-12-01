// LibreCom companion board bring-up: push-to-talk walkie talkie.
//
// Hold PTT to talk. Audio is 8 kHz mono, compressed with Codec2 1600 and sent
// over SX1262 LoRa (SF10 / 500 kHz) in 160 ms packets. Everyone else listens.
//
// Buttons:
//   Button 1 - next screen (main / RSSI / SNR / loss / spectrum scan / settings);
//              on the settings screen it steps through the items first
//   Button 2 - action for the current screen:
//                main: reset stats, graph: clear history, scan: reset peak hold,
//                settings: change the selected item
// Serial commands:
//   t = toggle 1 kHz test tone (also sent over the air while PTT is held)
//   l = toggle local mic -> headphone loopback (via the ESP32)
//   c = toggle local mic -> Codec2 encode/decode -> headphone loopback
//   b = toggle analog mic -> HPL bypass (inside the codec)
//   +/- = mic gain up/down 6 dB
//   p = cycle LoRa modulation profile, f = cycle frequency, w = cycle TX power
//   s = run a spectrum scan and print it, o = toggle display sleep
//   d = dump codec status, a = capture raw mic I2S frames, r = reset stats

#include <Arduino.h>
#include <Preferences.h>
#include <RadioLib.h>
#include <SPI.h>
#include <Wire.h>
#include <codec2.h>
#include <driver/i2s.h>

#include "codec.h"
#include "config.h"
#include "state.h"
#include "ui.h"

SharedState g;
IntervalStats gInterval;
portMUX_TYPE gIntervalLock = portMUX_INITIALIZER_UNLOCKED;

// ---------------------------------------------------------------------------
// Packet format
// ---------------------------------------------------------------------------
static constexpr uint8_t PACKET_MAGIC = 0x4C;  // 'L'

struct __attribute__((packed)) AudioPacket {
  uint8_t magic;
  uint8_t seq;
  uint8_t frames[C2_FRAMES_PER_PACKET][C2_FRAME_BYTES];  // Codec2 1600
};

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------
static SX1262 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO1, PIN_LORA_RESET, PIN_LORA_BUSY, SPI,
                                 SPISettings(8000000, MSBFIRST, SPI_MODE0));
static Preferences prefs;

static TaskHandle_t radioTaskHandle = nullptr;
static QueueHandle_t txQueue = nullptr;

// Raw I2S capture for debugging (filled by the audio task on request)
static constexpr size_t CAPTURE_FRAMES = 8000;  // 1 second
static int16_t captureL[CAPTURE_FRAMES], captureR[CAPTURE_FRAMES];
static volatile size_t captureIdx = CAPTURE_FRAMES;  // == CAPTURE_FRAMES means idle/done

// ---------------------------------------------------------------------------
// Jitter buffer: radio task pushes, audio task pops
// ---------------------------------------------------------------------------
static constexpr size_t JB_SIZE = 8192;  // 1 s
static int16_t jbBuf[JB_SIZE];
static size_t jbHead = 0, jbCount = 0;
static bool jbPlaying = false;
static portMUX_TYPE jbLock = portMUX_INITIALIZER_UNLOCKED;

static void jbPush(const int16_t *s, size_t n) {
  portENTER_CRITICAL(&jbLock);
  for (size_t i = 0; i < n; i++) {
    if (jbCount == JB_SIZE) {  // overflow: drop oldest
      jbHead = (jbHead + 1) % JB_SIZE;
      jbCount--;
    }
    jbBuf[(jbHead + jbCount) % JB_SIZE] = s ? s[i] : 0;
    jbCount++;
  }
  portEXIT_CRITICAL(&jbLock);
}

// Fills out[] with n samples, or silence while (re)buffering.
static void jbPop(int16_t *out, size_t n) {
  portENTER_CRITICAL(&jbLock);
  if (!jbPlaying && jbCount >= JITTER_PREBUFFER_SAMPLES) jbPlaying = true;
  if (jbPlaying && jbCount >= n) {
    for (size_t i = 0; i < n; i++) {
      out[i] = jbBuf[jbHead];
      jbHead = (jbHead + 1) % JB_SIZE;
    }
    jbCount -= n;
    portEXIT_CRITICAL(&jbLock);
    return;
  }
  bool underrun = jbPlaying;
  jbPlaying = false;
  portEXIT_CRITICAL(&jbLock);
  if (underrun) g.underruns++;
  memset(out, 0, n * sizeof(int16_t));
}

static void jbClear() {
  portENTER_CRITICAL(&jbLock);
  jbHead = jbCount = 0;
  jbPlaying = false;
  portEXIT_CRITICAL(&jbLock);
}

static size_t jbLevel() {
  portENTER_CRITICAL(&jbLock);
  size_t n = jbCount;
  portEXIT_CRITICAL(&jbLock);
  return n;
}

// ---------------------------------------------------------------------------
// I2S (ESP32 is slave, codec drives BCLK/WCLK)
// ---------------------------------------------------------------------------
static bool i2sBegin() {
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_SLAVE | I2S_MODE_TX | I2S_MODE_RX);
  cfg.sample_rate = AUDIO_SAMPLE_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count = 6;
  cfg.dma_buf_len = C2_FRAME_SAMPLES;
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;

  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_I2S_BCLK;
  pins.ws_io_num = PIN_I2S_WCLK;
  pins.data_out_num = PIN_I2S_DOUT;
  pins.data_in_num = PIN_I2S_DIN;

  if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK) return false;
  if (i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK) return false;
  i2s_zero_dma_buffer(I2S_NUM_0);
  return true;
}

// ---------------------------------------------------------------------------
// Audio task: paced by the codec's I2S clock, one 40 ms Codec2 frame per
// iteration. Encodes while talking; received audio is decoded by the radio
// task and arrives here as PCM through the jitter buffer.
// ---------------------------------------------------------------------------
static void audioTask(void *) {
  static int16_t frames[C2_FRAME_SAMPLES * 2];  // interleaved L/R
  static int16_t mono[C2_FRAME_SAMPLES];
  CODEC2 *enc = codec2_create(CODEC2_MODE_1600);
  CODEC2 *loopDec = codec2_create(CODEC2_MODE_1600);  // for the 'c' loopback test
  AudioPacket pkt;
  pkt.magic = PACKET_MAGIC;
  uint8_t seq = 0;
  int frameIdx = 0;  // Codec2 frames filled in pkt so far
  bool wasTx = false;

  for (;;) {
    size_t bytes = 0;
    i2s_read(I2S_NUM_0, frames, sizeof(frames), &bytes, portMAX_DELAY);
    size_t n = bytes / (2 * sizeof(int16_t));

    for (size_t i = 0; i < n && captureIdx < CAPTURE_FRAMES; i++) {
      captureL[captureIdx] = frames[2 * i];
      captureR[captureIdx] = frames[2 * i + 1];
      captureIdx++;
    }

    // Mic is on the left ADC only; the right ADC is powered off and reads 0,
    // so summing makes this independent of L/R slot ordering.
    int16_t peak = 0;
    for (size_t i = 0; i < n; i++) {
      int32_t s = (int32_t)frames[2 * i] + frames[2 * i + 1];
      s = constrain(s, -32768, 32767);
      mono[i] = (int16_t)s;
      int16_t a = abs(mono[i]);
      if (a > peak) peak = a;
    }
    g.micPeak = peak;

    // 1 kHz at 8 kHz = 8 samples per cycle, about -6 dBFS
    static int16_t tone[C2_FRAME_SAMPLES];
    if (g.tone) {
      static const int16_t sine[8] = {0, 11585, 16384, 11585, 0, -11585, -16384, -11585};
      static uint8_t phase = 0;
      for (size_t i = 0; i < n; i++) tone[i] = sine[phase++ & 7];
    }

    bool tx = g.ptt;
    if (tx && !wasTx) {
      jbClear();
      frameIdx = 0;
    }
    if (tx && n == C2_FRAME_SAMPLES) {
      codec2_encode(enc, pkt.frames[frameIdx], g.tone ? tone : mono);
      if (++frameIdx == C2_FRAMES_PER_PACKET) {
        frameIdx = 0;
        pkt.seq = seq++;
        if (xQueueSend(txQueue, &pkt, 0) != pdTRUE) g.txDropped++;
      }
    }
    if (!tx && wasTx && frameIdx > 0) {
      // PTT released mid-packet: pad with silence and send, so the end of
      // the last word isn't clipped
      memset(mono, 0, sizeof(mono));
      while (frameIdx < C2_FRAMES_PER_PACKET) codec2_encode(enc, pkt.frames[frameIdx++], mono);
      frameIdx = 0;
      pkt.seq = seq++;
      if (xQueueSend(txQueue, &pkt, 0) != pdTRUE) g.txDropped++;
    }
    wasTx = tx;

    // Output: test tone, loopback, or received audio (silence while talking)
    if (tx) {
      memset(mono, 0, sizeof(mono));
    } else if (g.tone) {
      memcpy(mono, tone, sizeof(mono));
    } else if (g.codecLoopback && n == C2_FRAME_SAMPLES) {
      uint8_t bits[C2_FRAME_BYTES];
      codec2_encode(enc, bits, mono);
      codec2_decode(loopDec, mono, bits);
    } else if (g.loopback) {
      // mono already holds the mic
    } else {
      jbPop(mono, n);
    }
    for (size_t i = 0; i < n; i++) {
      frames[2 * i] = mono[i];
      frames[2 * i + 1] = mono[i];
    }
    size_t want = n * 2 * sizeof(int16_t);
    i2s_write(I2S_NUM_0, frames, want, &bytes, pdMS_TO_TICKS(100));
    if (bytes != want) g.i2sWriteShort++;
  }
}

// ---------------------------------------------------------------------------
// Radio task: transmits while PTT is held, otherwise listens
// ---------------------------------------------------------------------------
static void IRAM_ATTR onDio1() {
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(radioTaskHandle, &woken);
  portYIELD_FROM_ISR(woken);
}

static bool applyProfile(uint8_t idx) {
  const RadioProfile &p = RADIO_PROFILES[idx];
  radio.standby();
  int st = radio.setSpreadingFactor(p.sf);
  if (st == RADIOLIB_ERR_NONE) st = radio.setBandwidth(p.bwKhz);
  if (st == RADIOLIB_ERR_NONE) st = radio.setCodingRate(p.cr);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[radio] profile %s failed: %d\n", p.name, st);
    return false;
  }
  g.profile = idx;
  g.noiseFloor = NAN;  // noise depends on rx bandwidth; re-measure
  Serial.printf("[radio] profile %s: SF%u, bw %.0f kHz, CR 4/%u, %lu ms on air\n", p.name, p.sf, p.bwKhz, p.cr,
                (unsigned long)(radio.getTimeOnAir(sizeof(AudioPacket)) / 1000));
  return true;
}

// Sample the channel's instantaneous RSSI as a noise floor estimate. Only
// called when nothing has been received for a while; sampling right after a
// packet reads high (receiver still recovering from a strong signal).
// Individual readings jump around by several dB, so average in linear power.
static void sampleNoise() {
  float mw = powf(10.0f, radio.getRSSI(false) / 10.0f);
  static float avgMw = NAN;
  if (isnan(g.noiseFloor)) avgMw = NAN;  // reset after a frequency/bandwidth change
  avgMw = isnan(avgMw) ? mw : avgMw + 0.05f * (mw - avgMw);
  g.noiseFloor = 10.0f * log10f(avgMw);
  portENTER_CRITICAL(&gIntervalLock);
  gInterval.noiseSumMw += mw;
  gInterval.noiseN++;
  portEXIT_CRITICAL(&gIntervalLock);
}

static bool applyPower(uint8_t idx) {
  int st = radio.setOutputPower(TX_POWERS[idx]);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[radio] setOutputPower %d failed: %d\n", TX_POWERS[idx], st);
    return false;
  }
  g.powerIdx = idx;
  Serial.printf("[radio] TX power %d dBm\n", TX_POWERS[idx]);
  return true;
}

// One sweep of the 902-928 MHz band, measuring instantaneous RSSI per bin.
static void scanSweep() {
  if (g.scanPeakReset) {
    for (float &p : g.scanPeak) p = NAN;
    g.scanPeakReset = false;
  }
  for (int i = 0; i < SCAN_BINS; i++) {
    if (!g.scanActive || g.ptt) return;
    radio.standby();
    radio.setFrequency(SCAN_START_MHZ + i * SCAN_STEP_MHZ, true);
    radio.startReceive();
    delayMicroseconds(1000);  // RSSI settle
    float sumMw = 0, mx = -200;
    for (int k = 0; k < 4; k++) {
      float r = radio.getRSSI(false);
      sumMw += powf(10.0f, r / 10.0f);
      mx = max(mx, r);
      delayMicroseconds(250);
    }
    g.scanCur[i] = 10.0f * log10f(sumMw / 4);
    if (isnan(g.scanPeak[i]) || mx > g.scanPeak[i]) g.scanPeak[i] = mx;
  }
  g.scanSweeps++;
}

static bool applyFrequency(uint8_t idx) {
  radio.standby();
  int st = radio.setFrequency(RADIO_FREQS[idx]);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[radio] setFrequency %.1f failed: %d\n", RADIO_FREQS[idx], st);
    return false;
  }
  g.freqIdx = idx;
  g.noiseFloor = NAN;
  Serial.printf("[radio] frequency %.1f MHz\n", RADIO_FREQS[idx]);
  return true;
}

static void radioTask(void *) {
  enum { MODE_NONE, MODE_RX, MODE_TX, MODE_SCAN } mode = MODE_NONE;
  AudioPacket pkt;
  CODEC2 *dec = codec2_create(CODEC2_MODE_1600);
  static int16_t pcm[C2_FRAME_SAMPLES];
  int lastSeq = -1;
  uint32_t lastNoiseMs = 0;
  uint32_t lastPttMs = 0;

  for (;;) {
    if (g.statsResetRequest) {
      g.rxPackets = g.rxLost = g.rxBad = g.txPackets = g.txDropped = g.underruns = 0;
      lastSeq = -1;
      g.statsResetRequest = false;
    }

    int8_t req = g.profileRequest;
    if (req >= 0) {
      g.profileRequest = -1;
      if (applyProfile(req)) {
        prefs.putUChar("profile", req);
        lastSeq = -1;
      }
      mode = MODE_NONE;
    }

    req = g.powerRequest;
    if (req >= 0) {
      g.powerRequest = -1;
      radio.standby();
      if (applyPower(req)) prefs.putUChar("power", req);
      mode = MODE_NONE;
    }

    req = g.freqRequest;
    if (req >= 0) {
      g.freqRequest = -1;
      if (applyFrequency(req)) {
        prefs.putUChar("freq", req);
        lastSeq = -1;
      }
      mode = MODE_NONE;
    }

    if (g.scanActive && !g.ptt) {
      mode = MODE_SCAN;
      scanSweep();
      vTaskDelay(1);
      continue;
    }
    if (mode == MODE_SCAN) {  // leaving scan: retune to the operating channel
      radio.standby();
      radio.setFrequency(RADIO_FREQS[g.freqIdx], true);
      mode = MODE_NONE;
    }

    // After PTT is released, stay in TX until the audio task has queued the
    // padded final packet (within one 40 ms frame) and the queue drains
    if (g.ptt) lastPttMs = millis();
    if (g.ptt || (mode == MODE_TX && (uxQueueMessagesWaiting(txQueue) > 0 || millis() - lastPttMs < 60))) {
      if (mode != MODE_TX) {
        radio.standby();
        mode = MODE_TX;
      }
      if (xQueueReceive(txQueue, &pkt, pdMS_TO_TICKS(50)) != pdTRUE) continue;
      ulTaskNotifyTake(pdTRUE, 0);
      int st = radio.startTransmit((uint8_t *)&pkt, sizeof(pkt));
      if (st == RADIOLIB_ERR_NONE) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(300));  // TxDone (~113 ms at SF10)
        radio.finishTransmit();
        g.txPackets++;
      } else {
        Serial.printf("[radio] startTransmit failed: %d\n", st);
      }
      continue;
    }

    // Receive
    if (mode != MODE_RX) {
      xQueueReset(txQueue);
      ulTaskNotifyTake(pdTRUE, 0);
      radio.startReceive();
      mode = MODE_RX;
      lastSeq = -1;
    }
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20)) == 0) {
      // Idle channel: measure noise
      uint32_t now = millis();
      if (now - g.lastRxMs > 400 && now - lastNoiseMs >= 20) {
        sampleNoise();
        lastNoiseMs = now;
      }
      continue;
    }

    size_t len = radio.getPacketLength();
    int st = radio.readData((uint8_t *)&pkt, min(len, sizeof(pkt)));
    float rssi = radio.getRSSI();
    float snr = radio.getSNR();
    radio.startReceive();

    if (st != RADIOLIB_ERR_NONE || len != sizeof(pkt) || pkt.magic != PACKET_MAGIC) {
      g.rxBad++;
      portENTER_CRITICAL(&gIntervalLock);
      gInterval.bad++;
      portEXIT_CRITICAL(&gIntervalLock);
      continue;
    }

    // Conceal short gaps with silence so playback timing stays intact
    uint32_t lost = 0;
    if (lastSeq >= 0) {
      uint8_t gap = (uint8_t)(pkt.seq - (uint8_t)lastSeq - 1);
      if (gap > 0 && gap < 128) {
        lost = gap;
        if (gap <= 2) jbPush(nullptr, gap * SAMPLES_PER_PACKET);
      }
    }
    lastSeq = pkt.seq;

    int16_t peak = 0;
    for (int f = 0; f < C2_FRAMES_PER_PACKET; f++) {
      codec2_decode(dec, pcm, pkt.frames[f]);
      for (int i = 0; i < C2_FRAME_SAMPLES; i++) peak = max<int16_t>(peak, abs(pcm[i]));
      jbPush(pcm, C2_FRAME_SAMPLES);
    }
    if (peak > g.rxPeak) g.rxPeak = peak;

    g.rxPackets++;
    g.rxLost += lost;
    g.lastRssi = rssi;
    g.lastSnr = snr;
    g.lastRxMs = millis();

    portENTER_CRITICAL(&gIntervalLock);
    gInterval.rx++;
    gInterval.lost += lost;
    gInterval.rssiSum += rssi;
    gInterval.snrSum += snr;
    gInterval.rssiN++;
    portEXIT_CRITICAL(&gIntervalLock);
  }
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
static bool radioBegin(uint8_t profile, uint8_t freqIdx, uint8_t powerIdx) {
  const RadioProfile &p = RADIO_PROFILES[profile];
  SPI.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_NSS);
  int st = radio.begin(RADIO_FREQS[freqIdx], p.bwKhz, p.sf, p.cr, RADIO_SYNC_WORD, TX_POWERS[powerIdx],
                       RADIO_PREAMBLE_SYMBOLS, RADIO_TCXO_VOLTAGE);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[radio] begin failed: %d\n", st);
    return false;
  }
  g.profile = profile;
  g.freqIdx = freqIdx;
  g.powerIdx = powerIdx;
  radio.setCRC(true);
  radio.setDio2AsRfSwitch(true);
  radio.setCurrentLimit(140);
  // Keep the TCXO running between packets so each TX doesn't pay a 5 ms
  // oscillator start-up.
  st = radio.setStandbyXOSC(true);
  if (st != RADIOLIB_ERR_NONE) Serial.printf("[radio] setStandbyXOSC failed: %d\n", st);
  radio.setDio1Action(onDio1);
  Serial.printf("[radio] %.1f MHz, %d dBm, profile %s: SF%u, bw %.0f kHz, CR 4/%u, %lu ms on air\n",
                RADIO_FREQS[freqIdx], TX_POWERS[powerIdx], p.name, p.sf, p.bwKhz, p.cr,
                (unsigned long)(radio.getTimeOnAir(sizeof(AudioPacket)) / 1000));
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nLibreCom companion bring-up");

  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_LED_GREEN, OUTPUT);
  digitalWrite(PIN_LED_RED, HIGH);
  digitalWrite(PIN_LED_GREEN, HIGH);
  pinMode(PTT_PIN, PTT_ACTIVE_LEVEL == LOW ? INPUT_PULLUP : INPUT);
  pinMode(PIN_BUTTON_1, INPUT_PULLUP);
  pinMode(PIN_BUTTON_2, INPUT_PULLUP);

  prefs.begin("librecom", false);
  uint8_t profile = prefs.getUChar("profile", 0);
  if (profile >= NUM_RADIO_PROFILES) profile = 0;
  uint8_t freqIdx = prefs.getUChar("freq", DEFAULT_FREQ_IDX);
  if (freqIdx >= NUM_RADIO_FREQS) freqIdx = DEFAULT_FREQ_IDX;
  uint8_t powerIdx = prefs.getUChar("power", 0);
  if (powerIdx >= NUM_TX_POWERS) powerIdx = 0;
  for (int i = 0; i < SCAN_BINS; i++) g.scanCur[i] = g.scanPeak[i] = NAN;

  ui::begin();
  ui::bootMessage("codec...");

  Wire1.begin(PIN_CODEC_SDA, PIN_CODEC_SCL, 400000);
  g.codecOk = codec::begin(Wire1, PIN_CODEC_RESET);
  Serial.printf("[codec] %s\n", g.codecOk ? "OK" : "FAILED (no I2C ACK at 0x18)");

  ui::bootMessage("radio...");
  g.radioOk = radioBegin(profile, freqIdx, powerIdx);
  Serial.printf("[radio] %s\n", g.radioOk ? "OK" : "FAILED");

  if (!i2sBegin()) Serial.println("[i2s] driver install failed");
  if (g.codecOk) codec::dumpStatus();

  txQueue = xQueueCreate(4, sizeof(AudioPacket));
  // Codec2 keeps large working buffers on the stack
  xTaskCreatePinnedToCore(audioTask, "audio", 32768, nullptr, 10, nullptr, 1);
  if (g.radioOk) xTaskCreatePinnedToCore(radioTask, "radio", 32768, nullptr, 9, &radioTaskHandle, 0);

  digitalWrite(PIN_LED_RED, LOW);
  digitalWrite(PIN_LED_GREEN, LOW);
}

// ---------------------------------------------------------------------------
// Loop: buttons, serial commands, LEDs, UI, serial log
// ---------------------------------------------------------------------------
static void printCaptureStats(const char *name, const int16_t *x) {
  int32_t mn = 32767, mx = -32768;
  int64_t sum = 0;
  for (size_t i = 0; i < CAPTURE_FRAMES; i++) {
    mn = min<int32_t>(mn, x[i]);
    mx = max<int32_t>(mx, x[i]);
    sum += x[i];
  }
  float mean = (float)sum / CAPTURE_FRAMES;
  double sq = 0;
  for (size_t i = 0; i < CAPTURE_FRAMES; i++) sq += (x[i] - mean) * (x[i] - mean);
  float rms = sqrt(sq / CAPTURE_FRAMES);
  Serial.printf("[capture] %s: min %6ld  max %6ld  mean %8.1f  ac-rms %8.1f (%.1f dBFS)\n", name, (long)mn,
                (long)mx, mean, rms, rms > 0 ? 20 * log10f(rms / 32768.0f) : -120.0f);
}

static void runCapture() {
  Serial.println("[capture] recording 1 s of raw I2S input... (talk now)");
  captureIdx = 0;
  while (captureIdx < CAPTURE_FRAMES) delay(10);
  printCaptureStats("slot 0 (L)", captureL);
  printCaptureStats("slot 1 (R)", captureR);
  Serial.println("[capture] first 32 frames (L, R):");
  for (int i = 0; i < 32; i++) Serial.printf("  %6d %6d\n", captureL[i], captureR[i]);
}

static void printScan() {
  bool wasActive = g.scanActive;
  g.scanPeakReset = true;
  g.scanActive = true;
  uint32_t target = g.scanSweeps + 5;
  uint32_t t0 = millis();
  while (g.scanSweeps < target && millis() - t0 < 5000) delay(10);
  g.scanActive = wasActive;
  Serial.printf("[scan] %d sweeps, %.1f-%.1f MHz (avg dBm / peak dBm)\n", 5, SCAN_START_MHZ,
                SCAN_START_MHZ + (SCAN_BINS - 1) * SCAN_STEP_MHZ);
  for (int i = 0; i < SCAN_BINS; i++) {
    float f = SCAN_START_MHZ + i * SCAN_STEP_MHZ;
    int bar = (int)constrain((g.scanPeak[i] + 120.0f) / 2.0f, 0.0f, 40.0f);
    Serial.printf("  %6.1f  %6.1f  %6.1f  %.*s\n", f, g.scanCur[i], g.scanPeak[i], bar,
                  "########################################");
  }
}

// Debounced active-low button; returns true once per press.
struct Button {
  uint8_t pin;
  bool stable = false, last = false;
  uint32_t changedMs = 0;
  explicit Button(uint8_t p) : pin(p) {}
  bool pressed(uint32_t now) {
    bool down = digitalRead(pin) == LOW;
    if (down != last) {
      last = down;
      changedMs = now;
    }
    if (down != stable && now - changedMs >= 30) {
      stable = down;
      return down;
    }
    return false;
  }
};
static Button button1(PIN_BUTTON_1), button2(PIN_BUTTON_2);

static void handleSerial() {
  static bool bypass = false;
  static float micGain = MIC_PGA_GAIN_DB;
  while (Serial.available()) {
    int c = Serial.read();
    switch (c) {
      case 't':
        g.tone = !g.tone;
        Serial.printf("[test] tone %s\n", g.tone ? "ON" : "off");
        break;
      case 'l':
        g.loopback = !g.loopback;
        Serial.printf("[test] loopback %s\n", g.loopback ? "ON" : "off");
        break;
      case 'c':
        g.codecLoopback = !g.codecLoopback;
        Serial.printf("[test] Codec2 loopback %s\n", g.codecLoopback ? "ON" : "off");
        break;
      case 'b':
        bypass = !bypass;
        codec::setAnalogBypass(bypass);
        Serial.printf("[test] analog mic->HPL bypass %s\n", bypass ? "ON" : "off");
        break;
      case '+':
      case '-':
        micGain = constrain(micGain + (c == '+' ? 6.0f : -6.0f), 0.0f, 47.5f);
        codec::setMicGain(micGain);
        Serial.printf("[test] mic gain %.1f dB\n", micGain);
        break;
      case 'p': g.profileRequest = (g.profile + 1) % NUM_RADIO_PROFILES; break;
      case 'f': g.freqRequest = (g.freqIdx + 1) % NUM_RADIO_FREQS; break;
      case 'w': g.powerRequest = (g.powerIdx + 1) % NUM_TX_POWERS; break;
      case 's': printScan(); break;
      case 'o': ui::toggleSleep(); break;
      case 'd': codec::dumpStatus(); break;
      case 'a': runCapture(); break;
      case 'r':
        g.statsResetRequest = true;
        Serial.println("[test] stats reset");
        break;
    }
  }
}

void loop() {
  static uint32_t lastLog = 0;
  uint32_t now = millis();

  g.ptt = g.radioOk && digitalRead(PTT_PIN) == PTT_ACTIVE_LEVEL;
  bool b1 = button1.pressed(now), b2 = button2.pressed(now);
  if ((b1 || b2) && ui::wake()) {
    // first press only wakes the display
  } else {
    if (b1) ui::nextPage();
    if (b2) ui::action();
  }
  handleSerial();

  bool receiving = !g.ptt && g.lastRxMs != 0 && (now - g.lastRxMs) < 400;
  digitalWrite(PIN_LED_RED, g.ptt);
  digitalWrite(PIN_LED_GREEN, receiving);

  ui::tick(now);

  if (now - lastLog >= 1000) {
    lastLog = now;
    uint32_t rx = g.rxPackets, lost = g.rxLost;
    float lossAll = (rx + lost) ? 100.0f * lost / (rx + lost) : 0.0f;
    float rssi = g.lastRssi, noise = g.noiseFloor;
    Serial.printf("%.0f %s %ddBm ptt=%d rx=%lu lost=%lu loss1s=%.1f%% lossAll=%.1f%% bad=%lu rssi=%.1f noise=%.1f "
                  "snr=%.1f underruns=%lu tx=%lu txdrop=%lu jb=%u mic=%d\n",
                  RADIO_FREQS[g.freqIdx], RADIO_PROFILES[g.profile].name, TX_POWERS[g.powerIdx], g.ptt, (unsigned long)rx, (unsigned long)lost,
                  ui::lastIntervalLoss(), lossAll, (unsigned long)g.rxBad, rssi, noise, (float)g.lastSnr,
                  (unsigned long)g.underruns, (unsigned long)g.txPackets, (unsigned long)g.txDropped,
                  (unsigned)jbLevel(), g.micPeak);
  }

  delay(5);
}
