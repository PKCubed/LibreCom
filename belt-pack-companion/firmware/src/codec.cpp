#include "codec.h"
#include "config.h"

namespace codec {

static constexpr uint8_t I2C_ADDR = 0x18;
static TwoWire *bus = nullptr;
static uint8_t curPage = 0xFF;

static bool writeReg(uint8_t page, uint8_t reg, uint8_t val) {
  if (page != curPage) {
    bus->beginTransmission(I2C_ADDR);
    bus->write(0x00);
    bus->write(page);
    if (bus->endTransmission() != 0) return false;
    curPage = page;
  }
  bus->beginTransmission(I2C_ADDR);
  bus->write(reg);
  bus->write(val);
  return bus->endTransmission() == 0;
}

static int readReg(uint8_t page, uint8_t reg) {
  if (page != curPage && !writeReg(page, 0x00, page)) return -1;
  curPage = page;
  bus->beginTransmission(I2C_ADDR);
  bus->write(reg);
  if (bus->endTransmission(false) != 0) return -1;
  if (bus->requestFrom(I2C_ADDR, (uint8_t)1) != 1) return -1;
  return bus->read();
}

bool begin(TwoWire &wire, int resetPin) {
  bus = &wire;
  curPage = 0xFF;

  // Hardware reset (pin has a 10k pull-down on the board)
  pinMode(resetPin, OUTPUT);
  digitalWrite(resetPin, LOW);
  delay(5);
  digitalWrite(resetPin, HIGH);
  delay(5);

  bool ok = true;
  auto w = [&](uint8_t page, uint8_t reg, uint8_t val) { ok &= writeReg(page, reg, val); };

  w(0, 0x01, 0x01);  // software reset
  if (!ok) return false;
  delay(5);

  // ---- Clocks (page 0) ----
  w(0, 0x04, 0x00);  // CODEC_CLKIN = MCLK, PLL unused
  // DAC_MOD_CLK = 24.576M / NDAC 2 / MDAC: 4.096 MHz (MDAC 3) for 8/16 kHz,
  // 3.072 MHz (MDAC 4) for 24/48 kHz, so DOSR is an integer and DOSR x fs
  // stays in the datasheet's 2.8-6.2 MHz window.
  // ADC_MOD_CLK = 24.576M / NADC / MADC, with AOSR 128. NADC drops to 1 at
  // 48 kHz so MADC x AOSR / 32 still covers the PRB_R1 resource class.
  constexpr uint8_t MDAC = (4096000 % AUDIO_SAMPLE_RATE == 0) ? 3 : 4;
  constexpr uint32_t DAC_MOD_CLK = 24576000 / 2 / MDAC;
  constexpr uint16_t DOSR = DAC_MOD_CLK / AUDIO_SAMPLE_RATE;        // 512 @ 8k, 256 @ 16k, 128 @ 24k
  constexpr uint8_t NADC = AUDIO_SAMPLE_RATE > 24000 ? 1 : 2;
  constexpr uint8_t MADC = 24576000 / NADC / 128 / AUDIO_SAMPLE_RATE;  // 12 @ 8k, 6 @ 16k, 4 @ 24k/48k
  constexpr uint8_t BCLK_N = DAC_MOD_CLK / 32 / AUDIO_SAMPLE_RATE;     // 16 @ 8k, 8 @ 16k, 4 @ 24k, 2 @ 48k
  static_assert(DOSR * AUDIO_SAMPLE_RATE == DAC_MOD_CLK && MADC * 128 * NADC * AUDIO_SAMPLE_RATE == 24576000 &&
                    BCLK_N * 32 * AUDIO_SAMPLE_RATE == DAC_MOD_CLK,
                "AUDIO_SAMPLE_RATE must divide the 24.576 MHz MCLK evenly");
  w(0, 0x0B, 0x82);          // NDAC = 2, powered
  w(0, 0x0C, 0x80 | MDAC);   // MDAC, powered
  w(0, 0x0D, DOSR >> 8);     // DOSR (MSB)
  w(0, 0x0E, DOSR & 0xFF);   // DOSR (LSB)
  w(0, 0x12, 0x80 | NADC);   // NADC, powered
  w(0, 0x13, 0x80 | MADC);   // MADC, powered
  w(0, 0x14, 0x80);  // AOSR = 128

  // ---- Audio interface ----
  w(0, 0x1B, 0x0C);  // I2S, 16-bit, BCLK out, WCLK out (codec is master)
  w(0, 0x1D, 0x05);  // BDIV_CLKIN = DAC_MOD_CLK, keep BCLK/WCLK running when powered down
  w(0, 0x1E, 0x80 | BCLK_N);  // BCLK N, powered -> BCLK = 32 x fs

  // ---- Processing blocks ----
  w(0, 0x3C, 0x01);  // DAC PRB_P1
  w(0, 0x3D, 0x01);  // ADC PRB_R1

  // ---- Power (page 1). LDO_SELECT is tied high, LDOIN = 3.3 V ----
  w(1, 0x02, 0x09);  // power up AVDD LDO, analog blocks still disabled
  w(1, 0x01, 0x08);  // disable weak AVDD-DVDD connection
  w(1, 0x02, 0x01);  // enable master analog power, AVDD LDO on
  w(1, 0x0A, 0x3B);  // input CM 0.9 V, HP CM 1.65 V, LO CM 1.65 V, HP from LDOIN, LDOIN 1.8-3.6 V
  w(1, 0x03, 0x00);  // DAC left PTM_P3/4
  w(1, 0x04, 0x00);  // DAC right PTM_P3/4
  w(1, 0x3D, 0x00);  // ADC PTM_R4
  w(1, 0x47, 0x32);  // MICPGA startup delay 3.1 ms
  w(1, 0x7B, 0x01);  // REF charging time 40 ms
  w(1, 0x14, 0x25);  // HP soft-start for 47 uF coupling caps

  // ---- Mic input: IN1_L single-ended into left MICPGA ----
  w(1, 0x33, 0x68);  // MICBIAS on, 2.5 V, sourced from LDOIN
  w(1, 0x34, 0x80);  // IN1_L -> left MICPGA+ (20k)
  w(1, 0x36, 0x80);  // CM -> left MICPGA- (20k)
  w(1, 0x37, 0x00);  // nothing -> right MICPGA+
  w(1, 0x39, 0x00);  // nothing -> right MICPGA-
  w(1, 0x3B, (uint8_t)constrain(MIC_PGA_GAIN_DB * 2, 0, 95));  // left MICPGA unmuted
  w(1, 0x3C, 0x80);  // right MICPGA muted

  // ---- Headphone output ----
  w(1, 0x0C, 0x08);  // left DAC -> HPL
  w(1, 0x0D, 0x08);  // right DAC -> HPR
  w(1, 0x0E, 0x08);  // left DAC -> LOL (J4, handy for probing)
  w(1, 0x0F, 0x08);  // right DAC -> LOR
  w(1, 0x09, 0x3C);  // power up HPL, HPR, LOL, LOR
  w(1, 0x10, (uint8_t)(constrain(HP_GAIN_DB, -6, 29) & 0x3F));  // HPL unmuted
  w(1, 0x11, (uint8_t)(constrain(HP_GAIN_DB, -6, 29) & 0x3F));  // HPR unmuted
  w(1, 0x12, 0x00);  // LOL unmuted, 0 dB
  w(1, 0x13, 0x00);  // LOR unmuted, 0 dB

  // ---- ADC / DAC power (page 0) ----
  w(0, 0x51, 0x80);  // left ADC on, right ADC off
  w(0, 0x52, 0x08);  // left ADC unmuted, right muted
  w(0, 0x3F, 0xD4);  // both DACs on, L<-left data, R<-right data
  int8_t dacVol = (int8_t)constrain(DAC_VOLUME_DB * 2, -127, 48);
  w(0, 0x41, (uint8_t)dacVol);
  w(0, 0x42, (uint8_t)dacVol);
  w(0, 0x40, 0x00);  // unmute DACs

  if (!ok) return false;

  // Wait for the headphone drivers to finish soft-start (P0 R37: HPL/HPR powered flags)
  uint32_t t0 = millis();
  int flags = 0;
  while (millis() - t0 < 3000) {
    flags = readReg(0, 0x25);
    if (flags >= 0 && (flags & 0x22) == 0x22) break;
    delay(20);
  }
  Serial.printf("[codec] DAC flags 0x%02X after %lu ms\n", flags, millis() - t0);
  return true;
}

void setAnalogBypass(bool on) {
  // Routes the left MICPGA output (via the left mixer amp) straight to HPL,
  // skipping I2S and the DAC entirely.
  writeReg(1, 0x09, on ? 0x3E : 0x3C);  // + MAL power
  writeReg(1, 0x18, 0x00);              // MAL volume 0 dB
  writeReg(1, 0x0C, on ? 0x0A : 0x08);  // HPL <- LDAC (+ MAL)
}

void setMicGain(float db) {
  writeReg(1, 0x3B, (uint8_t)constrain((int)(db * 2), 0, 95));
}

void dumpStatus() {
  int dacFlags = readReg(0, 0x25);
  int dacFlags2 = readReg(0, 0x26);
  int adcFlags = readReg(0, 0x24);
  Serial.printf("[codec] P0 R36 ADC flags  0x%02X\n", adcFlags);
  Serial.printf("[codec] P0 R37 DAC flags  0x%02X  (LDAC %s, HPL %s, RDAC %s, HPR %s)\n", dacFlags,
                dacFlags & 0x80 ? "on" : "OFF", dacFlags & 0x20 ? "on" : "OFF",
                dacFlags & 0x08 ? "on" : "OFF", dacFlags & 0x02 ? "on" : "OFF");
  Serial.printf("[codec] P0 R38 DAC flags2 0x%02X\n", dacFlags2);
  Serial.printf("[codec] P0 R44 sticky     0x%02X\n", readReg(0, 0x2C));
  static const struct { uint8_t page, reg; const char *name; } regs[] = {
      {0, 0x0B, "NDAC"}, {0, 0x0C, "MDAC"}, {0, 0x1B, "IF ctrl"}, {0, 0x1E, "BCLK N"},
      {0, 0x3F, "DAC setup"}, {0, 0x40, "DAC mute"}, {0, 0x41, "L DAC vol"}, {0, 0x42, "R DAC vol"},
      {1, 0x01, "pwr cfg"}, {1, 0x02, "LDO ctrl"}, {1, 0x09, "out pwr"}, {1, 0x0A, "CM ctrl"},
      {1, 0x0C, "HPL route"}, {1, 0x0D, "HPR route"}, {1, 0x10, "HPL gain"}, {1, 0x11, "HPR gain"},
  };
  for (auto &r : regs)
    Serial.printf("[codec] P%u R%-3u %-10s 0x%02X\n", r.page, r.reg, r.name, readReg(r.page, r.reg));
}

}  // namespace codec
