# Art-Net 4 noda pro Prokyber ESP32-C6-BUG + ESP32-BUG-ETH

Firmware [led_gordijn_artnet_c6_eth](../firmware/esp32c6/led_gordijn_artnet_c6_eth/led_gordijn_artnet_c6_eth.ino) promění vývojovou desku **Prokyber ESP32-C6-BUG** (`ESP32-C6FH4`) nasazenou na Ethernet/PoE shield **Prokyber ESP32-BUG-ETH** (`W5500` + `DP1435-5V`) na kabelovou **Art-Net 4 nodu** pro dvoudrátový LED závěs Hello Fairy (400 pixelů, 20 × 20).

Zachovává původní časování sběrnice V13 (40 MHz RMT, plynulé proudění v jednom RMT přenosu se dvěma buffery v interní RAM a přesnými hranami po 83,33 ns vzorcích) a rozšiřuje jej o drátový UDP Art-Net přijímač, `ArtPoll`/`ArtPollReply` autodetekci, `ArtSync`, NVS konfiguraci a české webové rozhraní.

---

## 1. Schéma zapojení (KiCad 10)

Schéma bylo vytvořeno v **KiCad 10** (pouze schéma bez PCB) a prošlo kontrolou ERC s výsledkem **0 chyb, 0 varování**:
- KiCad projekt a schéma: [`hardware/kicad/esp32c6_bug_eth_artnet.kicad_sch`](../hardware/kicad/esp32c6_bug_eth_artnet.kicad_sch) ([projekt](../hardware/kicad/esp32c6_bug_eth_artnet.kicad_pro))
- Tiskové PDF schéma: [`docs/esp32c6_bug_eth_artnet_schematic.pdf`](esp32c6_bug_eth_artnet_schematic.pdf)
- Exportované SVG z KiCadu: [`docs/esp32c6_bug_eth_artnet_schematic.svg`](esp32c6_bug_eth_artnet_schematic.svg)

![Schéma zapojení ESP32-C6-BUG + ESP32-BUG-ETH Art-Net noda (KiCad 10)](esp32c6_bug_eth_artnet_schematic.svg)

```text
Prokyber ESP32-C6-BUG + ESP32-BUG-ETH              Samostatný zdroj 5 V (min. 3–5 A)
┌─────────────────────────────────────┐            ┌─────────────────────────────────┐
│  RJ45 PoE (DP1435-5V: jen pro ESP)  │            │  +5 V DC ───────────▶ L+ závěsu │
│                                     │            │  GND (−) ───┬───────────────────┘
│  GPIO18 (H2 pin 7 / U2 pin 6) ──────┼── 220 Ω ───┼─▶ Gate      │
│                                     │            │     │       │
│                                     │            │   10 kΩ     │   N-MOSFET
│                                     │            │     │       │   Drain ──▶ L1− závěsu
│  GND (H1 pin 2 / U3 pin 11) ────────┼────────────┴─────┴───────┴── Source
└─────────────────────────────────────┘
```

> **Kritické bezpečnostní pravidlo pro napájení:**
> - PoE modul **SDAPO DP1435-5V** na shieldu `ESP32-BUG-ETH` poskytuje izolovaných **5 V / max. 1 A**. To stačí pro ESP32-C6 a W5500, **nikoli pro 400 LED závěsu**!
> - Při napájení desky přes **PoE** nebo **USB-C** napájejte závěs **vždy samostatným stabilním 5 V / 3–5 A zdrojem** a propojte **pouze společnou zem (`GND`)**. Nikdy nespojujte externích +5 V zdroje závěsu s pinem `+5Vin` desky, pokud je zároveň připojené PoE nebo USB-C!
> - Alternativně (bez PoE a bez USB-C) lze z jednoho silného 5 V / 3–5 A zdroje vést hvězdicově dvě oddělené větve: jednu na `L+`/`GND` závěsu a druhou na `+5Vin`/`GND` desky.
> - Závěs nesmí pod zátěží klesnout pod ~4,9 V (pokles na ~4,3 V způsobuje špatné barvy a rozpad signálu).
> - Nikdy nepřipojujte vodič `L1−` přímo na GPIO ESP32-C6.

---

## 2. Kompletní pinout (ověřeno podle schémat Prokyber)

Lišty na `ESP32-C6-BUG` (`H1`, `H2`) a protikusy na shieldu `ESP32-BUG-ETH` (`U3`, `U2`) mají vzájemně otočené číslování pinů (`1..12` vs `12..1`), proto tabulky uvádějí **obě čísla pinů** i označení signálu.

### Pravá lišta: `H1` (ESP32-C6-BUG) ↔ `U3` (ESP32-BUG-ETH)

| Pin H1 (C6) | Pin U3 (ETH) | Signál / GPIO | Funkce na deskách | Role v Art-Net firmwaru |
|---:|---:|---|---|---|
| 1 | 12 | `+3.3V` | Napájení 3,3 V z LDO `XC6210B332MR` | Nepřipojovat těžkou zátěž |
| **2** | **11** | **`GND`** | **Společná zem** | **Propojit se Source MOSFETu a mínusem 5 V zdroje závěsu** |
| 3 | 10 | `Vbatt` | Kladný pól Li-Po nabíječky `TP4057` | Nepoužito |
| 4 | 9 | `GNDBatt` | Chráněná zem baterie (`DW01+G`) | Nepoužito |
| 5 | 8 | `GPIO2` | **W5500 `MISO`** | Rezervováno pro Ethernet |
| 6 | 7 | `GPIO3` | Měření napětí baterie (dělič 1M/1M + 100 nF) | **Nepoužívat** pro digitální výstup |
| 7 | 6 | `GPIO4` | **W5500 `INTn`** (přerušení) | Rezervováno pro Ethernet |
| 8 | 5 | `GPIO5` | **W5500 `SCSn`** (SPI Chip Select) | Rezervováno pro Ethernet |
| 9 | 4 | `GPIO6` | **W5500 `SCLK`** (SPI Clock) | Rezervováno pro Ethernet |
| 10 | 3 | `GPIO7` | **W5500 `MOSI`** (SPI Data Out) | Rezervováno pro Ethernet |
| 11 | 2 | `+5Vin` | Vstup/sběrnice 5 V (z USB-C nebo PoE `DP1435-5V`) | Pouze pro napájení desky (max 1 A z PoE) |
| 12 | 1 | `GPIO9` | Tlačítko `BOOT` (10k pull-up na +3,3 V, strapping) | Bootloader / vstup |

### Levá lišta: `H2` (ESP32-C6-BUG) ↔ `U2` (ESP32-BUG-ETH)

| Pin H2 (C6) | Pin U2 (ETH) | Signál / GPIO | Funkce na deskách | Role v Art-Net firmwaru |
|---:|---:|---|---|---|
| 1 | 12 | `D−` (`GPIO12`) | USB Serial/JTAG `D−` (přes 22 Ω) | Natívní USB-C konzole a nahrávání |
| 2 | 11 | `D+` (`GPIO13`) | USB Serial/JTAG `D+` (přes 22 Ω) | Natívní USB-C konzole a nahrávání |
| 3 | 10 | `GPIO14` | Volné GPIO | Volné |
| 4 | 9 | `GPIO15` | Strapping pin (10k pull-up na +3,3 V) | Volné (pozor při bootu) |
| 5 | 8 | `TX0` (`GPIO16`) | Hardwarový UART0 TX | Volné |
| 6 | 7 | `RX0` (`GPIO17`) | Hardwarový UART0 RX | Volné |
| **7** | **6** | **`GPIO18`** | **Volné GPIO (SDIO_CMD / RMT TX)** | **RMT výstup → 220 Ω → Gate N-MOSFETu** |
| 8 | 5 | `GPIO19` | Volné GPIO | Volné |
| 9 | 4 | `GPIO20` | I2C `SCL` (STEMMA-QT `CN1`, 10k pull-up na `+3.3V_per`) | I2C sběrnice shieldu |
| 10 | 3 | `GPIO21` | I2C `SDA` (STEMMA-QT `CN1`, 10k pull-up na `+3.3V_per`) | I2C sběrnice shieldu |
| 11 | 2 | `GPIO22` | Volné GPIO | Volné |
| 12 | 1 | `GPIO23` | Volné GPIO | Volné |

### Interní piny a konektor STEMMA-QT (`CN1`)

| Rozhraní / Pin | GPIO / Zapojení | Poznámka |
|---|---|---|
| `LED1` (bílá LED na C6-BUG) | `GPIO8` (aktivní **LOW** přes 4,7 kΩ na +3,3 V) | Stavová LED nody (pomalé blikání = bez IP, svítí = ready, rychlé = DMX) |
| `W5500 RSTn` | Nepřipojeno k GPIO (`ETH_RST_PIN = -1`) | Řešeno interním RC resetem na shieldu |
| `CN1` pin 1..4 (STEMMA-QT) | `1: GND`, `2: +3.3V_per`, `3: GPIO21 (SDA)`, `4: GPIO20 (SCL)` | Napájeno z pomocného LDO `XC6206P332MR` (`U4`) |

---

## 2A. Seznam použitelných pinů (přehled volných vs. obsazených GPIO)

### Plně volné a čisté GPIO (doporučeno pro RMT a další periferie)
| GPIO | Pin `H2` (C6) / `U2` (ETH) | Elektrický stav na deskách | Doporučené použití |
|---|---|---|---|
| **`GPIO18`** | **`H2-7` / `U2-6`** | Čisté GPIO bez pull-upu a kondenzátoru | **Výstup RMT pro MOSFET Gate (výchozí ve firmwaru)** |
| **`GPIO14`** | `H2-3` / `U2-10` | Čisté GPIO | Volné (náhradní RMT / vstup / relé) |
| **`GPIO19`** | `H2-8` / `U2-5` | Čisté GPIO | Volné (náhradní RMT / PWM / GPIO) |
| **`GPIO22`** | `H2-11` / `U2-2` | Čisté GPIO | Volné (GPIO / SPI / vstup) |
| **`GPIO23`** | `H2-12` / `U2-1` | Čisté GPIO | Volné (GPIO / vstup) |

### Použitelné s omezením
| GPIO | Pin `H1`/`H2` | Omezení na desce | Poznámka |
|---|---|---|---|
| **`GPIO16` (`TX0`)** | `H2-5` / `U2-8` | Sériový UART0 TX | Použitelné, pokud nepotřebujete UART0 (USB konzole jede přes GPIO12/13) |
| **`GPIO17` (`RX0`)** | `H2-6` / `U2-7` | Sériový UART0 RX | Použitelné jako vstup/výstup bez UART0 |
| **`GPIO15`** | `H2-4` / `U2-9` | Strapping pin + `10 kΩ` pull-up na `+3,3 V` | Při resetu nesmí být stažen k zemi pro normální boot |
| **`GPIO20` (`SCL`)** | `H2-9` / `U2-4` | Sběrnice I2C + `10 kΩ` pull-up na `+3.3V_per` (shield) | Pro I2C čidla/OLED (Qwiic `CN1`) nebo pomalé výstupy |
| **`GPIO21` (`SDA`)** | `H2-10` / `U2-3` | Sběrnice I2C + `10 kΩ` pull-up na `+3.3V_per` (shield) | Pro I2C čidla/OLED (Qwiic `CN1`) |
| **`GPIO9`** | `H1-12` / `U3-1` | Tlačítko `BOOT` + `10 kΩ` pull-up + strapping pin | Jen jako tlačítko / vstup po startu (LOW při resetu = bootloader) |

### Obsazené nebo nevhodné piny (NEPOUŽÍVAT pro externí zátěž)
| GPIO | Důvod obsazení / blokace |
|---|---|
| **`GPIO2, GPIO4, GPIO5, GPIO6, GPIO7`** | Rezervováno pro Ethernet W5500 (`MISO`, `INT`, `CS`, `SCK`, `MOSI`) |
| **`GPIO3`** | Připojeno na dělič baterie `1 MΩ / 1 MΩ` + `100 nF` kondenzátor (`C18`) — zpomaluje hrany a měří napětí |
| **`GPIO8`** | Interní bílá LED1 (`4,7 kΩ` na `+3,3 V`) + `10 kΩ` strapping pull-up (používá firmware jako stavovou LED) |
| **`GPIO12, GPIO13`** | Nativní USB-C `D−` / `D+` (`22 Ω` sériové odpory) |
| **`GPIO0, GPIO1`** | Interní `32,768 kHz` RTC krystal (není vyvedeno na lišty) |

---

## 3. Seznam použitelných MOSFETů a součástek spínacího stupně

Protože ESP32-C6 má logiku **3,3 V** a protokol závěsu používá krátké pulzy kolem **2,3–5,5 µs** (hrany v řádu stovek kHz) při proudu až **3–5 A**, musí být tranzistor **N-MOSFET typu Logic-Level** s nízkým prahovým napětím $V_{GS(th)}$ (ideálně $\le 1{,}5 - 2{,}0\text{ V}$), nízkým $R_{DS(on)}$ při $V_{GS} = 3{,}3\text{ V}$ a nízkou kapacitou hradla $Q_g$.

### Doporučené THT N-MOSFETy (TO-220 — snadné pájení a nepájivé pole)
*Pinout všech uvedených TO-220 typů při pohledu zepředu zleva doprava: **1 = Gate, 2 = Drain (kovové záda), 3 = Source**.*

| Typ | Pouzdro | $V_{DS}$ / $I_D$ | $R_{DS(on)}$ (@ 4–5 V) | $V_{GS(th)}$ | Poznámka |
|---|---|---|---|---|---|
| **`IRLZ44N`** | TO-220 | 55 V / 47 A | ~22–25 mΩ | 1,0–2,0 V | **Doporučená klasika (ve schématu)**, velmi dostupný |
| **`IRLZ34N`** | TO-220 | 55 V / 30 A | ~35 mΩ | 1,0–2,0 V | Menší vstupní kapacita než IRLZ44N, rychlé hrany |
| **`IRL540N`** | TO-220 | 100 V / 36 A | ~44 mΩ | 1,0–2,0 V | Plně spíná na 3,3 V (pozor: neplést s `IRF540N`!) |
| **`IRL3705N`** | TO-220 | 55 V / 89 A | ~10 mΩ | 1,0–2,0 V | Extrémně malý úbytek napětí, vyšší $Q_g$ (~98 nC) |
| **`FQP30N06L`** | TO-220 | 60 V / 32 A | ~35 mΩ | 1,0–2,5 V | Logic-level alternativa (označení **`L`** na konci) |
| **`STP36NF06L`** | TO-220 | 60 V / 30 A | ~35–45 mΩ | 1,0–2,5 V | STMicro logic-level alternativa |

### Doporučené SMD N-MOSFETy (kompaktní, velmi rychlé spínání)
| Typ | Pouzdro | $V_{DS}$ / $I_D$ | $R_{DS(on)}$ (@ 2,5 V) | $V_{GS(th)}$ | Poznámka |
|---|---|---|---|---|---|
| **`AO3400A`** | SOT-23 | 30 V / 5,7 A | ~28–33 mΩ | 0,65–1,45 V | **Špičková volba pro rychlé RMT hrany** ($Q_g \approx 6\text{ nC}$); je i v BOM C6-BUG |
| **`IRLML2502`** | SOT-23 | 20 V / 4,2 A | ~45 mΩ | 0,6–1,2 V | Výborně spíná už od 2,5 V |
| **`SI2302DS` / `DMG2302U`** | SOT-23 | 20 V / 2,8–3,6 A | ~55–85 mΩ | 0,45–1,2 V | Vhodné do cca 2,5–3 A trvale |
| **`AOD4184A`** | TO-252 (DPAK) | 40 V / 50 A | ~9 mΩ (@ 4,5 V) | 1,2–2,5 V | Velká proudová rezerva s chlazením na ploše PCB |
| **`IRLR2905` / `IRLR3705Z`** | TO-252 (DPAK) | 55 V / 42 A | ~27 mΩ (@ 4,5 V) | 1,0–2,0 V | SMD obdoba řady IRLZ |

### Nevhodné MOSFETy — **NEPOUŽÍVAT** s 3,3 V výstupem ESP32-C6
| Typ | Proč nefunguje spolehlivě |
|---|---|
| **`IRFZ44N`, `IRF540N`, `IRF520`, `IRF3205`** | Standardní (ne-logic-level) MOSFETy vyžadují $V_{GS} = 8 - 10\text{ V}$. Při 3,3 V jsou jen částečně pootevřené, hřejí se a deformují rychlé 2,3 µs pulzy. |
| **`2N7000`, `BS170`** | Malosignálové tranzistory (max ~200–500 mA, $R_{DS(on)} \approx 1 - 5\,\Omega$). Při proudu LED závěsu se přehřejí a shoří nebo způsobí obří úbytek napětí. |

### Ostatní součástky schématu
- **Rezistor `R1` do série s Gate:** `220 Ω` (1/4 W) mezi `GPIO18` a Gate (tlumí proudové špičky do kapacity hradla a chrání GPIO).
- **Pull-down rezistor `R2`:** `10 kΩ` mezi Gate a `GND` (drží MOSFET spolehlivě vypnutý během resetu a před inicializací RMT).
- **Filtrační kondenzátory na 5 V větvi závěsu:** `C1 = 470 µF / 16 V` (elektrolytický) + `C2 = 100 nF` (keramický) co nejblíže svorkovnici `J2` závěsu (potlačují krátké poklesy napětí při spínání).
- **Napájecí zdroj závěsu (`J1`):** stabilní `5 V DC / 3 A – 5 A`.

---

## 4. Konfigurace a používání Art-Net 4 nody

### Síť a IP adresa
- **Výchozí režim:** DHCP přes Ethernet (`W5500`, 20 MHz SPI).
- **Automatický Art-Net fallback:** Pokud DHCP server neodpoví do **8 s** od připojení kabelu, noda si automaticky nastaví statickou IP **`2.0.0.100`**, masku **`255.0.0.0`**, bránu **`2.0.0.1`**.
- **Webové rozhraní:** Po získání IP otevřete `http://<IP_NODU>/` (české rozhraní, ukládání nastavení do NVS paměti).

### Art-Net 4 adresace a mapování pixelů
- **Port:** `UDP 6454`
- **Autodetekce (`ArtPoll` / `ArtPollReply`):** Noda odpovídá na `ArtPoll` se jménem `HF-ArtNet` a hlásí 3 výstupní DMX porty (15bitová Art-Net 4 adresa; pokud 3 po sobě jdoucí univerza přetečou hranici 16 univerz v Sub-Netu, odešle druhou `ArtPollReply` s `BindIndex = 2`).
- **Počet kanálů:** `400 pixelů × 3 (RGB) = 1200 DMX kanálů`, tj. **3 po sobě jdoucí univerza** (výchozí `Net 0, Sub-Net 0, Universe 0, 1, 2`).
  - `510 ch/uni` (výchozí): Uni 0 = pixely 0..169 (510 ch), Uni 1 = pixely 170..339 (510 ch), Uni 2 = pixely 340..399 (180 ch). Toto nastavení používá většina softwarů (QLC+, xLights, Resolume, Madrix, TouchDesigner), aby se RGB trojice nelámaly přes hranici univerza.
  - `512 ch/uni`: souvislý proud 1200 kanálů bez mezery na konci univerza.
- **Mapování 20×20 matice (nastavitelné ve Web UI):**
  - `0` (**2D Matice**, výchozí): vstupní DMX snímek je řádek po řádku zleva doprava, shora dolů (`x=0..19, y=0..19`) a firmware jej automaticky přemapuje na fyzické pořadí závěsu `(19 - x) * 20 + y` (adresa 0 = vpravo nahoře, adresa 399 = vlevo dole).
  - `1` (**Raw drát**): DMX pixely `0..399` jdou přímo na drátové indexy `0..399`.
  - `2` (**2D Serpentine**): vstupní 2D matice s lichými řádky pozpátku → fyzické pořadí závěsu.
- **Bezpečné škálování jasu:** Hodnoty DMX `0..255` se lineárně škálují na `0..maxLevel` (výchozí a ověřené maximum `31`, v rozsahu `1..31`).
- **Synchronizace (`ArtSync`):** Podporováno. Pokud ovladač neposílá `ArtSync`, snímek se automaticky potvrdí při doručení posledního (3.) univerza nebo po 8 ms okně.
- **Výpadek signálu:** Nastavitelně buď drží poslední snímek (`HOLD`), nebo po timeoutu (výchozí 5000 ms) přejde do `Blackout`.

### Stavová LED (`GPIO8`, bílá LED na ESP32-C6-BUG)
- **Pomalé blikání (1 Hz):** Ethernet odpojen nebo čeká na IP adresu.
- **Trvale svítí:** IP adresa přidělena, připraveno (nebo běží lokální testovací vzor).
- **Rychlé blikání (5 Hz):** Aktivně přijímá Art-Net DMX snímky (poslední paket < 250 ms).
- **Velmi rychlé blikání:** Chyba RMT / alokace (viz sériová konzole).

### Sériová konzole (`115200 baud` přes USB-C)
- `x` – přepnout na **Art-Net Live**
- `k` – **Blackout** (testovací vzor 21)
- `0`..`9` – původní V13 testovací a referenční režimy
- `+` / `-` – změna limitu jasu (`1..31`, za běhu)
- `s` / `r` – zastavit / spustit RMT na hranici snímku
- `p` – stav RMT a režimu
- `e` – stav Ethernetu a statistiky Art-Net
- `F` – tovární reset NVS a restart
- `h` / `?` – nápověda

---

## 5. Kompilace a nahrání (`arduino-cli` / Arduino IDE)

### Pomocí `arduino-cli`

```powershell
& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile `
  --fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=default `
  --warnings all `
  --output-dir build/esp32c6_artnet `
  firmware/esp32c6/led_gordijn_artnet_c6_eth
```

Nahrání do desky (nahraďte `COMx` reálným portem z `arduino-cli board list`):

```powershell
& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" upload `
  --fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=default `
  --port COMx `
  --input-dir build/esp32c6_artnet `
  firmware/esp32c6/led_gordijn_artnet_c6_eth
```

### Pomocí Arduino IDE
1. Otevřete `firmware/esp32c6/led_gordijn_artnet_c6_eth/led_gordijn_artnet_c6_eth.ino`.
2. Vyberte desku **ESP32C6 Dev Module**.
3. Nastavte **USB CDC On Boot: Enabled**, **Flash Mode: DIO**, **Flash Size: 4MB (32Mb)**, **Partition Scheme: Default 4MB with spiffs**.
4. Zkompilujte a nahrajte.
