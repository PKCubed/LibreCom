# Companion Board Bring-up Firmware

Push-to-talk walkie talkie for proving out the companion board + Heltec V3.

- 8 kHz, 16-bit mono PCM, uncompressed
- SX1262 GFSK, 200 kbps, 915 MHz, 22 dBm (all in `src/config.h`)
- 120 samples (15 ms) per packet, ~10 ms airtime each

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

Bitrate (200 or 300 kbps), frequency (903-927 MHz in 3 MHz steps) and TX
power (22 down to -9 dBm) are
saved to flash. Both radios must be on the same
setting to hear each other.

The scan screen sweeps 902-928 MHz in 0.4 MHz bins: bars are the current
sweep, dots are peak hold, the triangle marks the operating channel.

Graphs show one point per second over the last ~2 minutes, newest on the
right. "SNR~" is an estimate: packet RSSI minus the noise floor measured
between packets (the SX1262 only reports a true SNR for LoRa).

Serial commands: `t` test tone (sent over the air while PTT is held),
`l` ESP32 mic loopback, `b` analog mic->HPL bypass in the codec, `+`/`-` mic
gain, `p` cycle bitrate, `f` cycle frequency, `w` cycle TX power, `s` print a spectrum scan,
`o` toggle display sleep, `d` dump codec status, `a` raw mic capture,
`r` reset stats. A stats line is printed once per second.

## Hardware notes (rev 1)

- The codec is the I2S clock master, running off the 24.576 MHz oscillator
  on MCLK. The ESP32 is an I2S slave.
- The `I2S_BCLK` / `I2S_WCLK` net labels are swapped relative to the codec
  pins (GPIO2 -> codec BCLK, GPIO38 -> codec WCLK). Firmware accounts for it.
