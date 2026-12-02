#pragma once

#include <Arduino.h>
#include <IPAddress.h>
#include <Preferences.h>
#include <cstring>
#include "driver/gpio.h"
#include "pixel_patterns.h"

// Verified Prokyber ESP32-C6-BUG + ESP32-BUG-ETH hardware mapping
static constexpr gpio_num_t CURTAIN_OUTPUT_PIN = GPIO_NUM_18; // Header H2-7 / Shield U2-6 -> 220R -> MOSFET Gate
static constexpr int STATUS_LED_PIN = 8;                      // On-board white LED1 (active-LOW)

// W5500 SPI Ethernet on ESP32-BUG-ETH shield
static constexpr int ETH_CS_PIN = 5;         // H1-8 / U3-5 (SCSn)
static constexpr int ETH_IRQ_PIN = 4;        // H1-7 / U3-6 (INTn)
static constexpr int ETH_RST_PIN = -1;       // RSTn not routed to ESP32-C6 GPIO
static constexpr int ETH_SPI_SCK_PIN = 6;    // H1-9 / U3-4 (SCLK)
static constexpr int ETH_SPI_MISO_PIN = 2;   // H1-5 / U3-8 (MISO)
static constexpr int ETH_SPI_MOSI_PIN = 7;   // H1-10 / U3-3 (MOSI)
static constexpr int32_t ETH_PHY_ADDR = 1;
static constexpr uint8_t ETH_SPI_FREQ_MHZ = 20;

// STEMMA-QT / Qwiic I2C connector (CN1 on ESP32-BUG-ETH, 10k pull-ups to +3.3V_per)
static constexpr int I2C_SDA_PIN = 21; // H2-10 / U2-9
static constexpr int I2C_SCL_PIN = 20; // H2-9 / U2-8

static constexpr char NVS_NAMESPACE[] = "hf_artnet";
static constexpr uint32_t CONFIG_MAGIC = 0x48464134u; // "HFA4"

enum MappingMode : uint8_t {
  MAP_2D_MATRIX = 0,     // DMX row-major (x=0..19, y=0..19) -> physical (19-x)*20 + y
  MAP_RAW_WIRE = 1,      // DMX pixel 0..399 -> physical wire index 0..399
  MAP_2D_SERPENTINE = 2  // DMX 2D serpentine rows -> physical (19-x)*20 + y
};

enum LossBehavior : uint8_t {
  LOSS_HOLD_LAST = 0,
  LOSS_BLACKOUT = 1
};

struct NodeConfig {
  bool useDhcp = true;
  uint32_t dhcpFallbackMs = 8000;
  IPAddress staticIp = IPAddress(2, 0, 0, 100);
  IPAddress staticMask = IPAddress(255, 0, 0, 0);
  IPAddress staticGw = IPAddress(2, 0, 0, 1);

  uint8_t artnetNet = 0;            // 0..127
  uint8_t artnetSubNet = 0;         // 0..15
  uint8_t artnetStartUniverse = 0;  // 0..15
  uint16_t channelsPerUniverse = 510; // 510 (170 RGB px) or 512 (packed)

  uint8_t mappingMode = MAP_2D_MATRIX;
  uint8_t maxLevel = RGB_LIMIT;     // 1..31 (tested safe amplitude limit)
  uint8_t lossBehavior = LOSS_HOLD_LAST;
  uint32_t lossTimeoutMs = 5000;    // 500..60000 ms

  char shortName[18] = "HF-ArtNet";
  char longName[64] = "HelloFairy 20x20 Art-Net Node (ESP32-C6-ETH)";
};

static inline void copyBoundedString(char *dst, size_t dstSize, const char *src, const char *fallback) {
  const char *use = (src && src[0] != '\0') ? src : fallback;
  std::strncpy(dst, use, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

static inline void sanitizeNodeConfig(NodeConfig &cfg) {
  if (cfg.dhcpFallbackMs < 2000) cfg.dhcpFallbackMs = 2000;
  if (cfg.dhcpFallbackMs > 60000) cfg.dhcpFallbackMs = 60000;
  if (static_cast<uint32_t>(cfg.staticIp) == 0u) cfg.staticIp = IPAddress(2, 0, 0, 100);
  if (static_cast<uint32_t>(cfg.staticMask) == 0u) cfg.staticMask = IPAddress(255, 0, 0, 0);
  if (static_cast<uint32_t>(cfg.staticGw) == 0u) cfg.staticGw = IPAddress(2, 0, 0, 1);

  if (cfg.artnetNet > 127) cfg.artnetNet = 127;
  if (cfg.artnetSubNet > 15) cfg.artnetSubNet = 15;
  if (cfg.artnetStartUniverse > 15) cfg.artnetStartUniverse = 15;
  cfg.channelsPerUniverse = (cfg.channelsPerUniverse == 512) ? 512 : 510;

  if (cfg.mappingMode > MAP_2D_SERPENTINE) cfg.mappingMode = MAP_2D_MATRIX;
  if (cfg.maxLevel < 1) cfg.maxLevel = 1;
  if (cfg.maxLevel > RGB_LIMIT) cfg.maxLevel = RGB_LIMIT;
  if (cfg.lossBehavior > LOSS_BLACKOUT) cfg.lossBehavior = LOSS_HOLD_LAST;
  if (cfg.lossTimeoutMs < 500) cfg.lossTimeoutMs = 500;
  if (cfg.lossTimeoutMs > 60000) cfg.lossTimeoutMs = 60000;

  copyBoundedString(cfg.shortName, sizeof(cfg.shortName), cfg.shortName, "HF-ArtNet");
  copyBoundedString(cfg.longName, sizeof(cfg.longName), cfg.longName,
                    "HelloFairy 20x20 Art-Net Node (ESP32-C6-ETH)");
}

static inline void loadNodeConfig(NodeConfig &cfg) {
  cfg = NodeConfig{};
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) {
    sanitizeNodeConfig(cfg);
    return;
  }
  const uint32_t magic = prefs.getUInt("magic", 0);
  if (magic == CONFIG_MAGIC) {
    cfg.useDhcp = prefs.getBool("useDhcp", cfg.useDhcp);
    cfg.dhcpFallbackMs = prefs.getUInt("dhcpMs", cfg.dhcpFallbackMs);
    cfg.staticIp = IPAddress(prefs.getUInt("ip", static_cast<uint32_t>(cfg.staticIp)));
    cfg.staticMask = IPAddress(prefs.getUInt("mask", static_cast<uint32_t>(cfg.staticMask)));
    cfg.staticGw = IPAddress(prefs.getUInt("gw", static_cast<uint32_t>(cfg.staticGw)));

    cfg.artnetNet = prefs.getUChar("net", cfg.artnetNet);
    cfg.artnetSubNet = prefs.getUChar("subnet", cfg.artnetSubNet);
    cfg.artnetStartUniverse = prefs.getUChar("uni", cfg.artnetStartUniverse);
    cfg.channelsPerUniverse = prefs.getUShort("chUni", cfg.channelsPerUniverse);

    cfg.mappingMode = prefs.getUChar("map", cfg.mappingMode);
    cfg.maxLevel = prefs.getUChar("maxLvl", cfg.maxLevel);
    cfg.lossBehavior = prefs.getUChar("lossBeh", cfg.lossBehavior);
    cfg.lossTimeoutMs = prefs.getUInt("lossMs", cfg.lossTimeoutMs);

    String sn = prefs.getString("shortName", cfg.shortName);
    String ln = prefs.getString("longName", cfg.longName);
    copyBoundedString(cfg.shortName, sizeof(cfg.shortName), sn.c_str(), "HF-ArtNet");
    copyBoundedString(cfg.longName, sizeof(cfg.longName), ln.c_str(),
                      "HelloFairy 20x20 Art-Net Node (ESP32-C6-ETH)");
  }
  prefs.end();
  sanitizeNodeConfig(cfg);
}

// Caller must ensure RMT transmission is stopped before writing to NVS flash.
static inline bool saveNodeConfig(const NodeConfig &inCfg) {
  NodeConfig cfg = inCfg;
  sanitizeNodeConfig(cfg);

  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) {
    return false;
  }
  prefs.putUInt("magic", CONFIG_MAGIC);
  prefs.putBool("useDhcp", cfg.useDhcp);
  prefs.putUInt("dhcpMs", cfg.dhcpFallbackMs);
  prefs.putUInt("ip", static_cast<uint32_t>(cfg.staticIp));
  prefs.putUInt("mask", static_cast<uint32_t>(cfg.staticMask));
  prefs.putUInt("gw", static_cast<uint32_t>(cfg.staticGw));

  prefs.putUChar("net", cfg.artnetNet);
  prefs.putUChar("subnet", cfg.artnetSubNet);
  prefs.putUChar("uni", cfg.artnetStartUniverse);
  prefs.putUShort("chUni", cfg.channelsPerUniverse);

  prefs.putUChar("map", cfg.mappingMode);
  prefs.putUChar("maxLvl", cfg.maxLevel);
  prefs.putUChar("lossBeh", cfg.lossBehavior);
  prefs.putUInt("lossMs", cfg.lossTimeoutMs);

  prefs.putString("shortName", cfg.shortName);
  prefs.putString("longName", cfg.longName);
  prefs.end();
  return true;
}

// Caller must ensure RMT transmission is stopped before clearing NVS flash.
static inline bool resetNodeConfig(NodeConfig &cfg) {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) {
    return false;
  }
  prefs.clear();
  prefs.end();
  cfg = NodeConfig{};
  sanitizeNodeConfig(cfg);
  return true;
}
