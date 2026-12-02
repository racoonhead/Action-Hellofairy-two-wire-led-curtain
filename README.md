# Hello Fairy two-wire RGB LED curtain

Measured protocol notes, raw logic-analyzer captures and working ESP32 firmware for one **400-pixel, 20 × 20 Hello Fairy curtain**. Power and pixel commands share the same two wires. A low-side N-channel MOSFET modulates the return conductor.

This project implements a working driver without a manufacturer datasheet. The classic ESP32 V13 implementation and an independently validated **ESP32-C3 SuperMini port** are included. Publication copies have Wi-Fi-only security hardening; timing, RGB, animations and the web UI are preserved. The exact pixel IC and official protocol name remain unknown. Compatibility with other Hello Fairy products is untested.

## What works

- Individual RGB control and the observed physical matrix mapping.
- Full 400-pixel frames, preserving the original shorter context blocks.
- Hearts, circles, rainbow, moving effects and solid colors.
- A self-contained local Wi-Fi web interface; no internet or original controller required.
- ESP32 GPIO18 and ESP32-C3 GPIO5, using continuous RMT streaming.

The C3 version passed the owner's final color, effect and web-control tests on a stable 5 V USB-C supply. Short raw gate captures also passed the timing checks, including captures during phone operation. This is **not** a calibrated analog characterization or a long-duration reliability guarantee. See [validation](docs/VALIDATION.md).

## Start here

| Topic | Document |
|---|---|
| Measured encoding, frame structure and unknown fields | [Protocol](docs/PROTOCOL.md) |
| MOSFET wiring, polarity and the power-sag failure | [Hardware and power](docs/HARDWARE.md) |
| Build, flash, Wi-Fi, serial and HTTP control | [Firmware](docs/FIRMWARE.md) |
| C3 memory limits and unchanged timing | [ESP32-C3 port](docs/ESP32_C3.md) |
| ESP32-C6-BUG + ETH Art-Net 4 node, KiCad schematic, pinout & MOSFETs | [ESP32-C6 Art-Net Node](docs/ESP32_C6_BUG_ETH_ARTNET.md) |
| What was actually measured or visually confirmed | [Validation and evidence](docs/VALIDATION.md) |
| Analyze the supplied captures yourself | [Reproducing the research](docs/REPRODUCING.md) |
| Unidentified chips and related research | [Open questions and sources](docs/OPEN_QUESTIONS.md) |
| Earlier mistakes and implementation lessons | [Research history](docs/HISTORY.md) |

## Quick start: ESP32-C3

1. Use a stable supply that remains approximately **5 V at the curtain under load**. The owner's previous PC USB path fell to 4.28–4.32 V and produced wrong colors, flashing and an unusable drain waveform. A different USB-C supply held 5 V and restored correct operation. Those values describe this setup, not a universal device voltage specification.
2. Wire the [low-side MOSFET circuit](docs/HARDWARE.md). Do not connect an ESP32 GPIO directly to L1−.
3. Copy `network_config.example.h` to `network_config.local.h` beside the sketch and replace the rejected placeholder with your own unique 16–63-character passphrase. The private file is ignored by Git. Then build the [C3 sketch](firmware/esp32c3/led_gordijn_signal_lab_v13_c3) with Arduino-ESP32 **3.3.12**, ESP32C3 Dev Module, USB CDC enabled, DIO and 4 MB flash. Full commands are in [firmware instructions](docs/FIRMWARE.md).
4. After startup, connect to the SSID and private passphrase you configured, then open `http://192.168.4.1`. WPA2-PSK is requested explicitly and verified before HTTP starts. No universal password or open-network fallback is shipped.
5. The pulsing red heart starts automatically. The existing interface is in Dutch. Settings are volatile.

## Prokyber ESP32-C6-BUG + ESP32-BUG-ETH (Art-Net 4 Node)

A wired **Art-Net 4** Ethernet node port for the **Prokyber ESP32-C6-BUG** stacked with the **Prokyber ESP32-BUG-ETH** (`W5500` + `DP1435-5V` PoE) shield. It preserves the measured V13 40 MHz RMT timing (`PLL_F80M / 2`, 96-symbol double-buffered streaming) while replacing Wi-Fi AP control with wired Ethernet (`UDP 6454`, `ArtPoll`/`ArtPollReply`, `ArtDMX`, `ArtSync`, 3 universes / 1200 channels, DHCP with `2.0.0.100/8` fallback, local Czech Web UI, and NVS persistence).

- **Full documentation (Czech):** [ESP32-C6-BUG + ETH Art-Net guide](docs/ESP32_C6_BUG_ETH_ARTNET.md)
- **KiCad 10 schematic (schematic only, no PCB):** [esp32c6_bug_eth_artnet.kicad_sch](hardware/kicad/esp32c6_bug_eth_artnet.kicad_sch) ([PDF](docs/esp32c6_bug_eth_artnet_schematic.pdf), [SVG](docs/esp32c6_bug_eth_artnet_schematic.svg))
- **Firmware sketch:** [led_gordijn_artnet_c6_eth.ino](firmware/esp32c6/led_gordijn_artnet_c6_eth/led_gordijn_artnet_c6_eth.ino)

### Pinout & usable pins summary

- **RMT MOSFET Gate output:** `GPIO18` (`H2-7` / `U2-6`) → `220 Ω` → Gate (`10 kΩ` pull-down to `GND`).
- **W5500 Ethernet SPI (on shield, reserved):** `SCLK = GPIO6`, `MOSI = GPIO7`, `MISO = GPIO2`, `CS = GPIO5`, `INT = GPIO4`, `RST = -1`.
- **Clean free GPIOs:** `GPIO14` (`H2-3`/`U2-10`), `GPIO18` (`H2-7`/`U2-6`, RMT out), `GPIO19` (`H2-8`/`U2-5`), `GPIO22` (`H2-11`/`U2-2`), `GPIO23` (`H2-12`/`U2-1`).
- **Usable with constraints:** `GPIO16/TX0`, `GPIO17/RX0`, `GPIO15` (strapping + `10 kΩ` pull-up), `GPIO20/SCL` & `GPIO21/SDA` (Qwiic I2C + `10 kΩ` pull-ups to `+3.3V_per`), `GPIO9` (`BOOT` + `10 kΩ` pull-up).
- **Avoid / reserved:** `GPIO2/4/5/6/7` (W5500), `GPIO3` (battery ADC divider `1M/1M` + `100 nF` cap `C18`), `GPIO8` (on-board active-LOW status `LED1` + strapping), `GPIO12/13` (USB-C `D−/D+`).

### Usable logic-level N-MOSFETs (3.3 V gate drive) & power safety

- **THT (TO-220, 1=G 2=D 3=S):** `IRLZ44N` (in schematic), `IRLZ34N`, `IRL540N`, `IRL3705N`, `FQP30N06L`, `STP36NF06L`.
- **SMD:** `AO3400A` (SOT-23, fast edges), `IRLML2502` (SOT-23), `SI2302DS` (SOT-23), `AOD4184A` (DPAK).
- **Do NOT use:** `IRFZ44N`, `IRF540N`, `IRF520` (require 8–10 V gate drive) or `2N7000`, `BS170` (too low current / high `Rds(on)`).
- **Power warning:** The shield's PoE module (`DP1435-5V`) is rated **5 V / 1 A max** and cannot power the 400-LED curtain. Power the curtain from a dedicated stable **5 V / 3–5 A** PSU (with `470 µF + 100 nF` decoupling near the curtain terminal) sharing **only `GND`** with the ESP32-C6-BUG + ETH stack.

### Capacity: LEDs per output & maximum outputs per ESP

- **Per output:** **400 independently addressable RGB pixels** (one 20 × 20 curtain = 1,200 DMX channels = 3 Art-Net universes, ~100 ms / ~10 FPS). Because all pixels share two parallel wires (`L+` / `L1−`) with factory-programmed addresses `0..399`, curtains cannot be daisy-chained like WS2812B. Multiple curtains on one MOSFET act as **mirrored clones** (size the MOSFET and 5 V PSU for the combined current).
- **Maximum independent outputs per chip** (each independent curtain requires 1 RMT TX channel + 1 N-MOSFET stage + 3 Art-Net universes):

| Chip / board | HW RMT TX channels | Max independent curtains (400 LEDs each) | Notes |
|---|---:|---:|---|
| **ESP32-C6** (Prokyber C6-BUG) | 2 (48 symbols each) | **1** (current) / **max 2** (800 LEDs, 6 uni) | Single-core, no RMT DMA; current firmware claims both blocks (96 symbols); 2 outputs require 48 sym/ch + on-the-fly encoding |
| **ESP32-C3** | 2 (48 symbols each) | **1** (current) / **max 2** (800 LEDs, 6 uni) | Single-core, no RMT DMA |
| **ESP32-S3** | 4 (48 symbols each) | **up to 4** (1,600 LEDs, 12 uni) | Dual-core, 1 DMA channel |
| **Classic ESP32** (e.g., WT32-ETH01, Olimex ESP32-POE) | 8 (64 symbols each) | **4** (at 128 sym) / **up to 8** (3,200 LEDs, 24 uni) | Dual-core, highest RMT TX channel count |

### Compile & upload (ESP32-C6)

```sh
arduino-cli compile --fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=default --output-dir build/esp32c6_artnet firmware/esp32c6/led_gordijn_artnet_c6_eth
arduino-cli upload  --fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=default --port YOUR_PORT --input-dir build/esp32c6_artnet firmware/esp32c6/led_gordijn_artnet_c6_eth
```

## Repository layout

```text
firmware/esp32/       classic ESP32 V13; Wi-Fi-only publication hardening
firmware/esp32c3/     validated GPIO5 C3 source
firmware/esp32c6/     Prokyber ESP32-C6-BUG + ESP32-BUG-ETH Art-Net 4 node
hardware/kicad/       KiCad 10 schematic for ESP32-C6-BUG + ETH node (no PCB)
captures/original/   nine original .sr captures, unchanged
captures/validation/ selected raw validation/failure captures and measurement index
evidence/            recorded analyses, mapping observations and provenance
tools/               offline decoding, timing audit and verification
docs/                current English documentation, C6 Art-Net Czech guide/PDF/SVG, and dated Dutch lab reports
```

The repository contains source rather than bundled Arduino/ESP-IDF binaries. Compilation regenerates the firmware. The final C3 application used in the hardware test is identified by SHA256 in [release evidence](evidence/final-c3-status.json).

## Reproduce the basic findings

```sh
python -m pip install -r requirements.txt
python tools/verify_dataset.py
python tools/verify_firmware.py
python tools/verify_manifest.py
```

The original dataset contains **115 complete 400-pixel blocks**. Its 114 shorter bounded blocks in the recordings with complete frames match the corresponding full-frame prefixes. The scripts operate offline and never open a serial port or modify hardware.

## Status and scope

Measured on this device: variable-length short/long pulse pairs; `00 01` preceding RGB data; MSB-first bytes; 400-pixel blocks; repeat/prefix context; confirmed matrix orientation. Unknown: the meaning of `00 01`, complete startup/address programming, formal timing tolerances, full brightness range, pixel IC and manufacturer protocol name. The software limit of 31 per channel is a tested application limit, **not proof of a five-bit protocol**.

Public-source comparisons are dated research notes, not a claim that nobody has documented this protocol elsewhere. This is an independent project, unaffiliated with Hello Fairy or any candidate chip manufacturer. Research combined hands-on measurements and owner observations with AI-assisted analysis and firmware development.

## Publication security

Read [Wi-Fi setup and security](docs/WIFI_SECURITY.md) and the [publication audit](docs/PUBLICATION_AUDIT.md). The original report of an open AP was resolved: the phone had remembered its password. The owner’s running firmware was not changed. Public source now requires private configuration; the Wi-Fi-only changes are compile-tested, not flashed/hardware-retested. The web API is local HTTP without separate user authentication; any authorized AP client can control the curtain.

## License

Project-authored code, documentation and contributed measurement data are provided under the [MIT License](LICENSE). External publications and manufacturer documentation retain their own rights; they are linked, not relicensed. See [provenance and publication notes](docs/PROVENANCE.md).
