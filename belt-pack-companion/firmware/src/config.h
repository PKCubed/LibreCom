#pragma once

// ---------------------------------------------------------------------------
// Companion board pins (see belt-pack-companion/companion-board schematic)
// ---------------------------------------------------------------------------
#define PIN_CODEC_SDA     5
#define PIN_CODEC_SCL     6
#define PIN_CODEC_RESET   33

// NOTE: on rev 1 the I2S_BCLK / I2S_WCLK net labels are swapped relative to
// the codec pins: GPIO2 (net "I2S_WCLK") lands on the codec's BCLK pin and
// GPIO38 (net "I2S_BCLK") lands on the codec's WCLK pin. The pin numbers
// below are what is physically wired to each codec pin.
#define PIN_I2S_BCLK      2     // -> codec BCLK (pin 2)
#define PIN_I2S_WCLK      38    // -> codec WCLK (pin 3)
#define PIN_I2S_DOUT      4     // ESP32 -> codec DIN  (speaker data)
#define PIN_I2S_DIN       34    // codec DOUT -> ESP32 (mic data)

#define PIN_LED_RED       45
#define PIN_LED_GREEN     46
#define PIN_BUTTON_1      19    // active low (10k pull-up on board)
#define PIN_BUTTON_2      20    // active low (10k pull-up on board)
#define PIN_BUTTON_PTT    26    // active high (10k pull-down on board), unused for now

// ---------------------------------------------------------------------------
// Heltec V3 on-board pins
// ---------------------------------------------------------------------------
#define PIN_BOOT_BUTTON   0     // used as PTT for now, active low
#define PIN_VEXT          36    // LOW = Vext on (powers the OLED)
#define PIN_OLED_SDA      17
#define PIN_OLED_SCL      18
#define PIN_OLED_RESET    21

#define PIN_LORA_NSS      8
#define PIN_LORA_SCK      9
#define PIN_LORA_MOSI     10
#define PIN_LORA_MISO     11
#define PIN_LORA_RESET    12
#define PIN_LORA_BUSY     13
#define PIN_LORA_DIO1     14

// PTT source. Swap to PIN_BUTTON_PTT / HIGH when moving to the real button.
#define PTT_PIN           PIN_BUTTON_PTT //PIN_BOOT_BUTTON
#define PTT_ACTIVE_LEVEL  HIGH

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
// Opus input rate: 8000, 16000, 24000 or 48000. The input rate caps the
// coded audio bandwidth (24 kHz -> 12 kHz super-wideband, 48 kHz -> 20 kHz
// fullband); below that Opus picks the bandwidth from the bitrate, unless
// forced with the 'n' serial command. At 12 kbps Opus codes wideband at
// most, so 16 kHz loses nothing; 24/48 kHz overloaded the ESP32-S3 encoder.
#define AUDIO_SAMPLE_RATE      16000
#define OPUS_FRAME_SAMPLES     (AUDIO_SAMPLE_RATE / 50)  // 20 ms per Opus frame
#define OPUS_FRAMES_PER_PACKET 4            // 80 ms of audio per packet
#define OPUS_MAX_FRAME_BYTES   30           // 12 kbps x 20 ms
#define OPUS_COMPLEXITY        5            // 0..10, CPU vs quality
#define SAMPLES_PER_PACKET     (OPUS_FRAME_SAMPLES * OPUS_FRAMES_PER_PACKET)
#define MIC_PGA_GAIN_DB        30           // codec MICPGA gain, 0..47.5 dB
#define DAC_VOLUME_DB          0            // codec DAC digital volume, -63.5..+24 dB
#define HP_GAIN_DB             0            // headphone driver gain, -6..+29 dB
// Playback starts once this much audio is buffered. One packet plus one
// Opus frame of slack covers arrival jitter and decode time.
#define JITTER_PREBUFFER_SAMPLES (SAMPLES_PER_PACKET + OPUS_FRAME_SAMPLES)

// ---------------------------------------------------------------------------
// Radio (SX1262 LoRa, 500 kHz)
// Each packet carries 4 Opus frames (80 ms), each with a 1-byte length, plus
// a 2-byte header. Each profile in state.h pairs a spreading factor with the
// highest constant Opus bitrate whose packet fits in ~75% of the 80 ms
// interval. 500 kHz LoRa counts as digital modulation under FCC 15.247, so
// no frequency hopping is needed.
// ---------------------------------------------------------------------------
// Frequency is selectable on the settings screen (list in state.h).
// TX power is selectable on the settings screen (list in state.h).
#define RADIO_PREAMBLE_SYMBOLS 8
#define RADIO_SYNC_WORD        0x12         // private network (not LoRaWAN 0x34)
#define RADIO_TCXO_VOLTAGE     1.8
