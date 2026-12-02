# Companion Board Bring-up Firmware

Push-to-talk walkie talkie for proving out the companion board + Heltec V3.

- 16 kHz mono (`AUDIO_SAMPLE_RATE`; 24/48 kHz overload the encoder), Opus CBR in 20 ms frames, 4 frames (80 ms) per packet
- SX1262 LoRa, 500 kHz, CR 4/5, 915 MHz, 22 dBm (`src/config.h`, `src/state.h`)
- Three modes, each the highest Opus bitrate that fits its spreading factor:

  | Mode | LoRa | Opus     | Packet | Airtime / 80 ms | Sensitivity (calc.) |
  | ---- | ---- | -------- | ------ | --------------- | ------------------- |
  | 6k   | SF8  | 6 kbps   | 66 B   | ~62 ms          | ~-121 dBm           |
  | 12k  | SF7  | 12 kbps  | 126 B  | ~56 ms          | ~-118.5 dBm         |

- About 200-250 ms mouth-to-ear latency
- Lost packets (up to 3 in a row) are filled by Opus packet loss concealment

## Build / flash

```bash
pio run -t upload -t monitor
```

## Controls

| Control       | Function                                                        |
| ------------- | --------------------------------------------------------------- |
| PTT           | Push to talk (`PTT_PIN` in `src/config.h`)                      |
| Button 1      | Next screen: main / RSSI / SNR / loss / spectrum scan / settings (steps through settings items first) |
| Button 2      | Main: reset stats. Graph: clear it. Scan: reset peak hold. Settings: change selected item |
| Red LED       | Transmitting                                                    |
| Green LED     | Receiving audio                                                 |

LoRa/Opus mode (6k or 12k), frequency (903-927 MHz in 3 MHz steps) and TX
power (22 down to -9 dBm) are
saved to flash. Both radios must be on the same
setting to hear each other.

The scan screen sweeps 902-928 MHz in 0.4 MHz bins: bars are the current
sweep, dots are peak hold, the triangle marks the operating channel.

Graphs show one point per second over the last ~2 minutes, newest on the
right. SNR is the SX1262's LoRa packet SNR. It goes negative near
sensitivity (about -10 dB is the SF8 limit, -7.5 dB for SF7) and saturates around
+10 dB on strong signals.

Serial commands: `t` test tone (sent over the air while PTT is held),
`l` ESP32 mic loopback, `k` cycle Opus encoder complexity (0-10), `c` mic -> Opus encode/decode -> headphone loopback
(to hear codec quality without a radio link; `p` changes its bitrate too),
`n` cycle forced Opus bandwidth (auto / NB / WB / SWB / FB), `b` analog mic->HPL bypass in the codec, `+`/`-` mic
gain, `p` cycle LoRa/Opus mode, `f` cycle frequency, `w` cycle TX power, `s` print a spectrum scan,
`o` toggle display sleep, `d` dump codec status, `a` raw mic capture,
`r` reset stats. A stats line is printed once per second, including the worst Opus
encode/decode time per 20 ms frame (`enc=`/`dec=`) and the bandwidth Opus
actually coded with (`bw=`). In auto, Opus picks about NB at 6 kbps and WB at
12 kbps.

## Hardware notes (rev 1)

- The codec is the I2S clock master, running off the 24.576 MHz oscillator
  on MCLK. The ESP32 is an I2S slave.
- The `I2S_BCLK` / `I2S_WCLK` net labels are swapped relative to the codec
  pins (GPIO2 -> codec BCLK, GPIO38 -> codec WCLK). Firmware accounts for it.
