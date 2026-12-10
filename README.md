# LibreCom
**An Open-Source, Long-Range, Sub-GHz Digital Intercom System**

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)
[![License: CERN-OHL-S](https://img.shields.io/badge/License-CERN--OHL--S-orange.svg)](https://ohwr.org/cern_ohl_s_v2.txt)

Welcome to the **LibreCom** repository. This project aims to build a fully open-source, digital wireless intercom system designed for live event production, theater crews, and other communication applications.

By combining the wall-penetrating power of **Sub-GHz radio**, high quality low bandwidth **OPUS audio compression**, and a custom **TDMA (Time-Division Multiple Access)** protocol, this system supports multiple simultaneous talkers and infinite listeners over distances that standard 2.4GHz/Wi-Fi systems cannot reach.

This project wont be quite as feature rich as the top-of-the-line communication systems on the market, but with it's incredibly low price and open-source nature, we hope for it to reach into the live event production world.

For setup instructions, see the [Quick Start guides](docs/quickstart/README.md).

## Sponsored by PCBWay!

<p align="center">
  <a href="https://www.pcbway.com/">
    <img src="docs/assets/logos/pcbway-logo.png" alt="PCBWay" width="300">
  </a>
</p>

A huge thank you to **[PCBWay](https://www.pcbway.com/)** for sponsoring LibreCom!

PCBWay is providing PCB fabrication and assembly for our prototype hardware. Hardware projects like this one need many board revisions to get RF layout, audio grounding, and power design right. Their support lets us iterate quickly without the cost of each spin slowing development down.

We're currently just about to order our first PCB revision, and once we get it back we'll upload pictures and share our experience here.

If you're building your own LibreCom hardware, the Gerber files in the production folders are ready to upload directly to PCBWay. They also offer **PCB assembly**, **stencils**, **3D printing**, and **CNC machining**, which are useful if you want a finished enclosure for your belt pack too.

**[Order LibreCom boards from PCBWay](https://www.pcbway.com/)**

---

## System Feature Goals

### Overall System
* **Low Latency:** Latency should be low enough such that conversations can be made quickly.
* **Flexibility:** Each belt pack should support any standard TRRS headset. The hub should allow analog connections as well to interface with other systems.

### The Belt Packs (End-User Nodes)
The belt packs are designed to be cheap, rugged, and feature-rich for live-event professionals.
* **Standard Headset Support:** Uses universal TRRS (3.5mm) headsets (CTIA).
* **Local IEM Mixing:** Features an external stereo input jack. You can plug in an In-Ear Monitor (IEM) pack or other device, and the belt pack will mix this audio locally with the coms feed fed into the headset.
* **Spatial Panning:** Comm audio can be software-panned entirely to the Left or Right ear, allowing users to separate crew chatter from program audio.
* **Audio Ducking** User's can configure the belt packs to duck other audio making way for priority talkers.
* **Physical Controls:**
  * Volume Knob
  * Push-To-Talk (PTT) Button
  * Push-To-Mute Button (Configurable to mute either the mic, the comm feed, or the local IEM feed)
* **VOX Support:** Voice Operated Exchange for hands-free operation without needing the PTT button.
* **Multiple Talk Groups:** More than one conversation space for separating teams like video and stage crews while keeping the ability to broadcast to specific or all talk groups.

### The Base Station (Central Matrix)
For structured events (theater, concerts), the system relies on a Base Station to act as the TDMA master clock and audio routing matrix.
* **Program Audio Injection:** Jacks to input external audio (like a Front-of-House stage mix) to be broadcast to all belt packs.
* **Hardware Outputs:** Multiple physical audio outputs on the base station that can be routed in software (e.g., routing "Talk Group A" to Output 1, and "Talk Group B" to Output 2 for the stage manager's console).
* **Web UI Management:** The base station hosts a local web server interface. Stage managers can connect via phone/laptop to change user volumes, assign talk groups, configure priorities, and monitor battery levels.

### Decentralized "Mesh" Mode (stretch goal)
No base station? No problem. The belt packs can be configured to operate in a completely decentralized mode. Perfect for outdoor sports (skiing, hiking, airsoft) where a group of friends can communicate directly point-to-point like highly advanced digital walkie-talkies.

---

## Hardware Architecture

The hardware is designed to decouple the heavy digital signal processing from the strict timing requirements of the radio link.

* **Belt Pack Main Processor (MCU):** ESP32-S3
* **Radio Transceiver:** SX1262
* **Audio Frontend:** I2S Audio DAC and ADC IC with amplification for both headphones and for a microphone.
* **The Hub:** Raspberry Pi Hat with custom hat including SX1262, I2S ADCs and DACs for physical audio IO, and some kind of physical user interface for quick adjustments to the system's configuration

---

## Repository layout

- [Hardware](hardware/) contains the KiCad projects for the [belt pack](hardware/belt-pack/), [companion board](hardware/belt-pack-companion/), and [hub](hardware/hub/), plus the [audio jack test notes](hardware/audio-jack-test-board/).
- [Software](software/) has folders for the [belt-pack firmware](software/belt-pack/), [hub Laravel app](software/hub/app/), and [hub C++ code](software/hub/cpp/). [Hub firmware](software/hub/firmware/) is reserved for future MCU code.
- [MCU tests](mcu-tests/) contains standalone audio-link experiments for the [RP2040 with Codec2](mcu-tests/rp2040-codec2-audio-link/), [RP2040 with ADPCM](mcu-tests/rp2040-adpcm-speech-link/), and [RP2350 with Codec2](mcu-tests/rp2350-codec2-audio-link/).

The [PortaCom 2000 reference photos](hardware/reference/portacom-2000/) document the system LibreCom is intended to replace. The [README artwork](docs/assets/logos/) lives under `docs/`.

Use a fresh `build-local/` directory when configuring the RP2040 ADPCM or RP2350 experiments. Their checked-in `build/` directories contain CMake caches from the previous locations.

## Licensing

To ensure this project remains open and beneficial to the community while allowing for commercial manufacturing:

* **Software / Firmware:** Licensed under the **GNU GPLv3**.
* **Hardware / PCBs:** Licensed under the **CERN-OHL-S** (Strongly Reciprocal). 

You are free to build, use, and sell this hardware. However, if you modify the circuit board designs or the firmware and distribute the resulting product, you must share your modifications back with the community under the same open licenses.
