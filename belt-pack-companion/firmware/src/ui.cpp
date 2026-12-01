#include "ui.h"

#include <U8g2lib.h>

#include <algorithm>

#include "config.h"
#include "state.h"

namespace ui {

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C display(U8G2_R0, PIN_OLED_RESET, PIN_OLED_SCL, PIN_OLED_SDA);

enum Page { PAGE_MAIN, PAGE_RSSI, PAGE_SNR, PAGE_LOSS, PAGE_SCAN, PAGE_SETTINGS, NUM_PAGES };
static uint8_t page = PAGE_MAIN;

enum SettingsItem { ITEM_BITRATE, ITEM_FREQ, ITEM_POWER, NUM_ITEMS };
static uint8_t settingsItem = 0;

static bool asleep = false;

// ---------------------------------------------------------------------------
// History: one point per second, newest at the right edge of the screen
// ---------------------------------------------------------------------------
static constexpr int HIST_LEN = 128;
struct History {
  float v[HIST_LEN];
  int head = 0;  // index of the next write
  void clear() {
    for (float &x : v) x = NAN;
  }
  void push(float x) {
    v[head] = x;
    head = (head + 1) % HIST_LEN;
  }
  float ago(int i) const { return v[(head - 1 - i + HIST_LEN) % HIST_LEN]; }  // 0 = newest
};
static History histRssi, histSnr, histLoss;

static void rollHistory() {
  IntervalStats s;
  portENTER_CRITICAL(&gIntervalLock);
  s = gInterval;
  gInterval = IntervalStats();
  portEXIT_CRITICAL(&gIntervalLock);

  float rssi = s.rssiN ? s.rssiSum / s.rssiN : NAN;
  float noise = s.noiseN ? 10.0f * log10f(s.noiseSumMw / s.noiseN) : (float)g.noiseFloor;
  histRssi.push(rssi);
  histSnr.push(isnan(rssi) ? NAN : estimateSnr(rssi, noise));
  histLoss.push((s.rx + s.lost) ? 100.0f * s.lost / (s.rx + s.lost) : NAN);
}

float lastIntervalLoss() { return histLoss.ago(0); }

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------
static void drawLevelMeter(int y, const char *label, int16_t peak) {
  // -60 dBFS .. 0 dBFS
  float db = peak > 0 ? 20.0f * log10f(peak / 32768.0f) : -60.0f;
  int w = (int)((constrain(db, -60.0f, 0.0f) + 60.0f) / 60.0f * 100.0f);
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, y + 8, label);
  display.drawFrame(26, y, 102, 8);
  display.drawBox(27, y + 1, w, 6);
}

static void drawGraph(const char *title, const char *unit, const History &h, float lo, float hi, float gridStep,
                      bool lowerIsBetter) {
  static constexpr int TOP = 12, BOTTOM = 63;
  char line[32];

  // Header: title, latest value, min/max over the visible window
  float latest = h.ago(0), mn = NAN, mx = NAN;
  for (int i = 0; i < HIST_LEN; i++) {
    float x = h.ago(i);
    if (isnan(x)) continue;
    if (isnan(mn) || x < mn) mn = x;
    if (isnan(mx) || x > mx) mx = x;
  }
  display.setFont(u8g2_font_5x7_tf);
  if (isnan(latest))
    snprintf(line, sizeof(line), "%s --", title);
  else
    snprintf(line, sizeof(line), "%s %.0f%s", title, latest, unit);
  display.drawStr(0, 7, line);
  if (!isnan(mn)) {
    // "worst" is min for RSSI/SNR, max for loss
    snprintf(line, sizeof(line), "worst %.0f", lowerIsBetter ? mx : mn);
    display.drawStr(128 - display.getStrWidth(line), 7, line);
  }

  auto yOf = [&](float v) {
    v = constrain(v, lo, hi);
    return BOTTOM - (int)lroundf((v - lo) / (hi - lo) * (BOTTOM - TOP));
  };

  // Dotted gridlines with small labels
  display.setFont(u8g2_font_4x6_tf);
  for (float gv = lo; gv <= hi + 0.01f; gv += gridStep) {
    int y = yOf(gv);
    for (int x = 0; x < 128; x += 4) display.drawPixel(x, y);
    snprintf(line, sizeof(line), "%.0f", gv);
    int ly = y == BOTTOM ? y - 1 : y + 6;
    display.drawStr(0, min(ly, BOTTOM), line);
  }

  // Data, newest on the right; gaps where there was no data
  int prevY = -1;
  for (int i = 0; i < HIST_LEN; i++) {
    int x = 127 - i;
    float v = h.ago(i);
    if (isnan(v)) {
      prevY = -1;
      continue;
    }
    int y = yOf(v);
    if (prevY >= 0)
      display.drawLine(x + 1, prevY, x, y);
    else
      display.drawPixel(x, y);
    prevY = y;
  }
}

static void drawMain(uint32_t now) {
  char line[32];
  bool receiving = !g.ptt && g.lastRxMs != 0 && (now - g.lastRxMs) < 200;

  display.setFont(u8g2_font_6x10_tf);
  const char *state = !g.codecOk  ? "CODEC FAIL"
                      : !g.radioOk ? "RADIO FAIL"
                      : g.ptt      ? "TALK"
                      : g.tone     ? "TONE"
                      : receiving  ? "RECEIVE"
                      : g.loopback ? "LOOPBACK"
                                   : "LISTEN";
  display.drawStr(0, 8, state);
  snprintf(line, sizeof(line), "%s %.0f", RADIO_PROFILES[g.profile].name, RADIO_FREQS[g.freqIdx]);
  display.drawStr(128 - display.getStrWidth(line), 8, line);
  display.drawHLine(0, 10, 128);

  float noise = g.noiseFloor;
  if (g.ptt) {
    snprintf(line, sizeof(line), "TX %lu  drop %lu", (unsigned long)g.txPackets, (unsigned long)g.txDropped);
    display.drawStr(0, 21, line);
  } else if (g.lastRxMs) {
    float rssi = g.lastRssi;
    float snr = estimateSnr(rssi, noise);
    if (isnan(snr))
      snprintf(line, sizeof(line), "RSSI %.0f  SNR --", rssi);
    else
      snprintf(line, sizeof(line), "RSSI %.0f  SNR~%.0f", rssi, snr);
    display.drawStr(0, 21, line);
  } else {
    display.drawStr(0, 21, "RSSI --   SNR --");
  }

  if (isnan(noise))
    snprintf(line, sizeof(line), "Noise --");
  else
    snprintf(line, sizeof(line), "Noise %.0f  TX %ddBm", noise, TX_POWERS[g.powerIdx]);
  display.drawStr(0, 31, line);

  uint32_t rx = g.rxPackets, lost = g.rxLost;
  float lossAll = (rx + lost) ? 100.0f * lost / (rx + lost) : 0.0f;
  float loss1s = histLoss.ago(0);
  if (isnan(loss1s))
    snprintf(line, sizeof(line), "Loss --  all %.1f%%", lossAll);
  else
    snprintf(line, sizeof(line), "Loss %.0f%%  all %.1f%%", loss1s, lossAll);
  display.drawStr(0, 41, line);

  snprintf(line, sizeof(line), "RX%lu L%lu B%lu", (unsigned long)rx, (unsigned long)lost, (unsigned long)g.rxBad);
  display.drawStr(0, 51, line);

  static int16_t micHold = 0, rxHold = 0;
  int16_t rp = g.rxPeak;
  g.rxPeak = 0;
  micHold = max<int>(g.micPeak, micHold - 2000);
  rxHold = max<int>(rp, rxHold - 2000);
  drawLevelMeter(55, receiving ? "RX" : "MIC", receiving ? rxHold : micHold);
}

static void drawScan() {
  static constexpr int TOP = 16, BOTTOM = 63;
  static constexpr float LO = -120, HI = -60;
  char line[32];

  // Floor = median of the current sweep; also find the strongest bin
  float sorted[SCAN_BINS];
  int n = 0, peakBin = -1;
  for (int i = 0; i < SCAN_BINS; i++) {
    float v = g.scanCur[i];
    if (isnan(v)) continue;
    sorted[n++] = v;
    if (!isnan(g.scanPeak[i]) && (peakBin < 0 || g.scanPeak[i] > g.scanPeak[peakBin])) peakBin = i;
  }
  display.setFont(u8g2_font_5x7_tf);
  if (n == 0) {
    display.drawStr(0, 7, "SCAN  sweeping...");
    return;
  }
  std::sort(sorted, sorted + n);
  snprintf(line, sizeof(line), "floor %.0f", sorted[n / 2]);
  display.drawStr(0, 7, line);
  if (peakBin >= 0) {
    snprintf(line, sizeof(line), "pk %.0f@%.1f", g.scanPeak[peakBin], SCAN_START_MHZ + peakBin * SCAN_STEP_MHZ);
    display.drawStr(128 - display.getStrWidth(line), 7, line);
  }

  auto yOf = [&](float v) { return BOTTOM - (int)lroundf((constrain(v, LO, HI) - LO) / (HI - LO) * (BOTTOM - TOP)); };

  // Gridlines every 20 dB
  display.setFont(u8g2_font_4x6_tf);
  for (float gv = LO; gv <= HI; gv += 20) {
    int y = yOf(gv);
    for (int x = 0; x < 128; x += 4) display.drawPixel(x, y);
    snprintf(line, sizeof(line), "%.0f", gv);
    display.drawStr(110, gv == LO ? y - 1 : y + 6, line);
  }

  // Bars = current sweep, dots = peak hold
  for (int i = 0; i < SCAN_BINS; i++) {
    int x = i * 2;
    if (!isnan(g.scanCur[i])) {
      int y = yOf(g.scanCur[i]);
      display.drawVLine(x, y, BOTTOM - y + 1);
    }
    if (!isnan(g.scanPeak[i])) display.drawPixel(x + 1, yOf(g.scanPeak[i]));
  }

  // Marker above the operating channel
  int cx = (int)lroundf((RADIO_FREQS[g.freqIdx] - SCAN_START_MHZ) / SCAN_STEP_MHZ) * 2;
  display.drawTriangle(cx - 2, 9, cx + 2, 9, cx, 13);
}

static void drawSettings() {
  char line[32];
  const RadioProfile &p = RADIO_PROFILES[g.profile];
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, 8, "SETTINGS");
  display.drawHLine(0, 10, 128);

  snprintf(line, sizeof(line), "%cBitrate %.0f kbps", settingsItem == ITEM_BITRATE ? '>' : ' ', p.bitrateKbps);
  display.drawStr(0, 22, line);
  snprintf(line, sizeof(line), "%cFreq %.1f MHz", settingsItem == ITEM_FREQ ? '>' : ' ', RADIO_FREQS[g.freqIdx]);
  display.drawStr(0, 32, line);
  snprintf(line, sizeof(line), "%cTX power %d dBm", settingsItem == ITEM_POWER ? '>' : ' ', TX_POWERS[g.powerIdx]);
  display.drawStr(0, 42, line);

  display.setFont(u8g2_font_5x7_tf);
  snprintf(line, sizeof(line), " dev %.0fk  rx bw %.0fk", p.freqDevKhz, p.rxBwKhz);
  display.drawStr(0, 52, line);
  display.drawStr(0, 63, "B1 next  B2 change. Match!");
}

// ---------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------
void begin() {
  pinMode(PIN_VEXT, OUTPUT);
  digitalWrite(PIN_VEXT, LOW);  // power the OLED
  delay(50);
  display.begin();
  histRssi.clear();
  histSnr.clear();
  histLoss.clear();
}

void bootMessage(const char *msg) {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, 10, "LibreCom bring-up");
  display.drawStr(0, 30, msg);
  display.sendBuffer();
}

void nextPage() {
  if (page == PAGE_SETTINGS && settingsItem + 1 < NUM_ITEMS) {
    settingsItem++;
    return;
  }
  settingsItem = 0;
  page = (page + 1) % NUM_PAGES;
  g.scanActive = page == PAGE_SCAN;
}

void toggleSleep() {
  asleep = !asleep;
  display.setPowerSave(asleep);
  Serial.printf("[ui] display %s\n", asleep ? "asleep" : "on");
}

bool wake() {
  if (!asleep) return false;
  toggleSleep();
  return true;
}

void action() {
  switch (page) {
    case PAGE_MAIN: g.statsResetRequest = true; break;
    case PAGE_RSSI: histRssi.clear(); break;
    case PAGE_SNR: histSnr.clear(); break;
    case PAGE_LOSS: histLoss.clear(); break;
    case PAGE_SCAN: g.scanPeakReset = true; break;
    case PAGE_SETTINGS:
      if (settingsItem == ITEM_BITRATE)
        g.profileRequest = (g.profile + 1) % NUM_RADIO_PROFILES;
      else if (settingsItem == ITEM_FREQ)
        g.freqRequest = (g.freqIdx + 1) % NUM_RADIO_FREQS;
      else
        g.powerRequest = (g.powerIdx + 1) % NUM_TX_POWERS;
      break;
  }
}

void tick(uint32_t now) {
  static uint32_t lastRoll = 0, lastDraw = 0;
  if (now - lastRoll >= 1000) {
    lastRoll += 1000;
    if (now - lastRoll >= 1000) lastRoll = now;  // don't try to catch up after a stall
    rollHistory();
  }
  if (asleep || now - lastDraw < 100) return;
  lastDraw = now;

  display.clearBuffer();
  switch (page) {
    case PAGE_MAIN: drawMain(now); break;
    case PAGE_RSSI: drawGraph("RSSI", "dBm", histRssi, -120, -40, 20, false); break;
    case PAGE_SNR: drawGraph("SNR~", "dB", histSnr, 0, 60, 10, false); break;
    case PAGE_LOSS: drawGraph("LOSS", "%", histLoss, 0, 100, 25, true); break;
    case PAGE_SCAN: drawScan(); break;
    case PAGE_SETTINGS: drawSettings(); break;
  }
  display.sendBuffer();
}

}  // namespace ui
