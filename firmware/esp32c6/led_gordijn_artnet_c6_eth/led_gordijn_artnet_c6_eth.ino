/*
  Hello Fairy Two-Wire LED Curtain - Art-Net 4 Wired Ethernet Node
  Hardware: Prokyber ESP32-C6-BUG + Prokyber ESP32-BUG-ETH (W5500 + PoE)
  Output:   GPIO18 -> 220 Ohm -> Low-side N-MOSFET gate (10 kOhm pull-down to GND)
  Timing:   40 MHz RMT (PLL_F80M / 2), 96-symbol double-buffered streaming (V13 exact edges)
*/

#include <Arduino.h>
#include <cstring>
#include <cstdio>
#include "esp_arduino_version.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include <ETH.h>
#include <Network.h>
#include <WebServer.h>

#include "capture_data.h"
#include "replay_timing.h"
#include "pixel_patterns.h"
#include "pixel_protocol.h"
#include "compile_checks.h"
#include "node_config.h"
#include "artnet_node.h"
#include "web_ui.h"

#include "soc/soc_caps.h"
#if !defined(CONFIG_IDF_TARGET_ESP32C6)
#error "This sketch requires ESP32C6 Dev Module (Prokyber ESP32-C6-BUG)."
#endif
#if ESP_ARDUINO_VERSION < ESP_ARDUINO_VERSION_VAL(3, 3, 0)
#error "Requires Arduino-ESP32 3.3.0 or newer."
#endif
static_assert(sizeof(rmt_symbol_word_t) == 4, "Unexpected RMT symbol layout");
static_assert(SOC_RMT_MEM_WORDS_PER_CHANNEL == 48, "Unexpected C6 RMT block size");
static_assert(SOC_RMT_TX_CANDIDATES_PER_GROUP == 2, "Unexpected C6 TX capacity");
#if !CONFIG_RMT_TX_ISR_HANDLER_IN_IRAM || !CONFIG_RMT_ENCODER_FUNC_IN_IRAM || !CONFIG_RMT_OBJ_CACHE_SAFE
#error "C6 streaming requires cache-safe RMT driver and IRAM encoder configuration."
#endif

static constexpr gpio_num_t OUTPUT_PIN = CURTAIN_OUTPUT_PIN;
static constexpr uint32_t RMT_HZ = 40000000;
static constexpr size_t HW_SYMBOLS = 96; // Claim both 48-symbol TX blocks on ESP32-C6
static constexpr int STOP_TIMEOUT_MS = 2000;
static constexpr uint32_t TEST_GAP_MS = 100;
static constexpr uint32_t TEST_GAP_TICKS = (RMT_HZ / 1000u) * TEST_GAP_MS;

enum OperatingMode : uint8_t {
  OP_ARTNET = 0,
  OP_TEST_PATTERN = 1
};

struct ReplayState {
  uint16_t *runs = nullptr;        // INTERNAL RAM; ISR-safe
  uint16_t *spareRuns = nullptr;   // main-loop-owned only after mux swap
  uint16_t *pendingRuns = nullptr; // immutable until ISR consumes at window boundary
  uint32_t pendingGeneration = 0;
  uint32_t activeGeneration = 0;
  size_t runCount = 0;
  size_t cursor = 0;
  uint32_t phase = 0;
  uint32_t gapTicksRemaining = 0;
  uint32_t gapRequested = 0;
  uint32_t gapsEncoded = 0;
  bool oneShot = false;
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  uint32_t stopRequested = 0;
  uint32_t cyclesEncoded = 0;
};

static ReplayState replay;
static rmt_channel_handle_t tx = nullptr;
static rmt_encoder_handle_t encoder = nullptr;
static size_t ramCapacity = 0;
static uint16_t *bufferA = nullptr;
static uint16_t *bufferB = nullptr;
static Pixel pixels[PIXEL_COUNT];
static Pixel artnetPixels[PIXEL_COUNT];

static NodeConfig cfg;
static ArtNetNode artnet;
static WebServer web(80);
static bool webStarted = false;

static OperatingMode opMode = OP_ARTNET;
static int selectedMode = 21; // Default test pattern = Blackout if switched to test
static bool contextPolicy = true;
static bool transmitting = false;
static bool faulted = false;

static uint8_t patternLevel = RGB_LIMIT;
static bool serpentine = false;
static bool patternDirty = false;
static uint32_t animationEpoch = 0;
static uint32_t lastQueuedStep = 0;
static uint32_t generationCounter = 0;
static uint32_t effectStepMs = 200;
static bool animationPaused = false;

static bool artnetFrameDirty = false;
static bool artnetBlackoutApplied = false;

static volatile bool ethStarted = false;
static volatile bool ethConnected = false;
static volatile bool ethHasIp = false;
static volatile uint32_t linkUpMs = 0;
static bool dhcpFallbackApplied = false;
static uint8_t ethMac[6] = {0};
static bool servicesActive = false;
static bool pendingReboot = false;
static uint32_t rebootAtMs = 0;

static const Capture &sourceCapture() {
  return CAPTURES[selectedMode < 4 ? selectedMode : 2];
}

static size_t IRAM_ATTR encodeReplay(const void *data, size_t dataSize,
    size_t symbolsWritten, size_t symbolsFree, rmt_symbol_word_t *symbols,
    bool *done, void *arg) {
  (void)data; (void)dataSize; (void)symbolsWritten;
  auto *st = static_cast<ReplayState *>(arg);
  *done = false;
  size_t used = 0;
  while (used < symbolsFree) {
    if (st->cursor == 0 && st->gapTicksRemaining == 0) {
      portENTER_CRITICAL_ISR(&st->mux);
      const bool finish = st->cyclesEncoded != 0 && (st->oneShot || st->stopRequested);
      if (!finish && st->cyclesEncoded != 0 && st->gapRequested && !st->gapTicksRemaining) {
        st->gapRequested = 0;
        st->gapTicksRemaining = TEST_GAP_TICKS;
        ++st->gapsEncoded;
      }
      if (!finish && st->pendingRuns) {
        uint16_t *old = st->runs;
        st->runs = st->pendingRuns;
        st->pendingRuns = nullptr;
        st->spareRuns = old;
        st->activeGeneration = st->pendingGeneration;
      }
      portEXIT_CRITICAL_ISR(&st->mux);
      if (finish) {
        *done = true;
        break;
      }
    }
    rmt_symbol_word_t symbol = {};
    if (st->gapTicksRemaining) {
      const uint32_t chunk = st->gapTicksRemaining > 65520u ? 65520u : st->gapTicksRemaining;
      symbol.duration0 = chunk / 2u;
      symbol.duration1 = chunk / 2u;
      symbol.level0 = 0;
      symbol.level1 = 0;
      symbols[used++] = symbol;
      st->gapTicksRemaining -= chunk;
      continue;
    }
    symbol.duration0 = sampleRunToTicks(st->runs[st->cursor], st->phase);
    symbol.level0 = 1;
    symbol.duration1 = sampleRunToTicks(st->runs[st->cursor + 1], st->phase);
    symbol.level1 = 0;
    symbols[used++] = symbol;
    st->cursor += 2;
    if (st->cursor == st->runCount) {
      st->cursor = 0;
      portENTER_CRITICAL_ISR(&st->mux);
      if (st->cyclesEncoded != UINT32_MAX) ++st->cyclesEncoded;
      portEXIT_CRITICAL_ISR(&st->mux);
    }
  }
  return used;
}

static uint32_t sourceCrc(const uint16_t *runs, size_t count) {
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < count; ++i) {
    for (unsigned shift = 0; shift <= 8; shift += 8) {
      crc ^= (runs[i] >> shift) & 0xffu;
      for (unsigned bit = 0; bit < 8; ++bit) {
        crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
      }
    }
  }
  return ~crc;
}

static void reportError(const char *where, esp_err_t e) {
  Serial.printf("ERROR %s: %s (%d). Output stopped.\n", where, esp_err_to_name(e), int(e));
  faulted = true;
}

static bool stopReplay() {
  if (!transmitting) return !faulted;
  portENTER_CRITICAL(&replay.mux);
  replay.stopRequested = 1;
  portEXIT_CRITICAL(&replay.mux);
  const esp_err_t e = rmt_tx_wait_all_done(tx, STOP_TIMEOUT_MS);
  if (e != ESP_OK) {
    rmt_disable(tx);
    digitalWrite(int(OUTPUT_PIN), LOW);
    transmitting = false;
    reportError("stop timeout", e);
    return false;
  }
  transmitting = false;
  return true;
}

static bool startReplay(bool oneShot) {
  if (faulted || !stopReplay()) return false;
  const bool useArtnetBuffer = (opMode == OP_ARTNET);
  const Capture &c = useArtnetBuffer ? CAPTURES[2] : sourceCapture();
  const bool generated = useArtnetBuffer || (selectedMode >= 4);
  if (generated && !contextPolicy) {
    Serial.println("Generated RGB requires context policy.");
    return false;
  }
  replay.runs = bufferA;
  replay.spareRuns = bufferB;
  replay.pendingRuns = nullptr;
  replay.pendingGeneration = replay.activeGeneration = 0;
  generationCounter = 0;

  const size_t first = contextPolicy ? 0 : c.frameFirstRun;
  const size_t count = contextPolicy ? c.runCount : c.frameRunCount;
  if ((count & 1u) || count == 0 || count > ramCapacity) {
    reportError("capture size", ESP_ERR_INVALID_SIZE);
    return false;
  }

  if (useArtnetBuffer) {
    encodePixels(replay.runs, artnetPixels);
  } else if (generated) {
    buildPixels(pixels, unsigned(selectedMode), 0, patternLevel, serpentine);
    encodePixels(replay.runs, pixels);
  } else {
    std::memcpy(replay.runs, c.runs + first, count * sizeof(uint16_t));
  }

  if (contextPolicy && !useArtnetBuffer && (!generated || selectedMode == 4) &&
      sourceCrc(replay.runs, count) != c.crc) {
    reportError("source CRC", ESP_FAIL);
    return false;
  }

  for (size_t i = 0; i < count; ++i) {
    uint32_t phase = 0;
    const uint16_t ticks = sampleRunToTicks(replay.runs[i], phase);
    if (ticks == 0 || ticks >= 32767) {
      reportError("duration range", ESP_ERR_INVALID_SIZE);
      return false;
    }
  }

  replay.runCount = count;
  replay.cursor = 0;
  replay.phase = 0;
  replay.gapTicksRemaining = 0;
  replay.oneShot = oneShot;
  portENTER_CRITICAL(&replay.mux);
  replay.stopRequested = 0;
  replay.gapRequested = 0;
  replay.gapsEncoded = 0;
  replay.cyclesEncoded = 0;
  portEXIT_CRITICAL(&replay.mux);

  esp_err_t e = rmt_encoder_reset(encoder);
  if (e != ESP_OK) { reportError("encoder reset", e); return false; }

  rmt_transmit_config_t config = {};
  config.loop_count = 0;
  config.flags.eot_level = 0;
  e = rmt_transmit(tx, encoder, replay.runs, count * sizeof(uint16_t), &config);
  if (e != ESP_OK) { reportError("rmt_transmit", e); return false; }

  transmitting = true;
  animationEpoch = millis();
  animationPaused = false;
  lastQueuedStep = 0;
  patternDirty = false;
  return true;
}

static bool queuePixelsBuffer(const Pixel *srcPixels) {
  if (!transmitting || faulted || replay.oneShot) return false;
  uint16_t *spare = nullptr;
  portENTER_CRITICAL(&replay.mux);
  if (!replay.pendingRuns && replay.spareRuns) {
    spare = replay.spareRuns;
    replay.spareRuns = nullptr;
  }
  portEXIT_CRITICAL(&replay.mux);
  if (!spare) return false;

  encodePixels(spare, srcPixels);
  portENTER_CRITICAL(&replay.mux);
  replay.pendingGeneration = ++generationCounter;
  replay.pendingRuns = spare;
  portEXIT_CRITICAL(&replay.mux);
  return true;
}

static void switchToArtNetMode() {
  opMode = OP_ARTNET;
  contextPolicy = true;
  artnet.consumeFrame(artnetPixels, cfg);
  artnetFrameDirty = true;
  artnetBlackoutApplied = false;
  if (!transmitting) {
    startReplay(false);
  } else if (queuePixelsBuffer(artnetPixels)) {
    artnetFrameDirty = false;
  }
}

static void switchToTestMode(int mode, uint8_t level, uint32_t stepMs) {
  const bool wasCapture = (opMode == OP_TEST_PATTERN && selectedMode < 4);
  opMode = OP_TEST_PATTERN;
  selectedMode = mode;
  patternLevel = level;
  effectStepMs = stepMs;
  contextPolicy = true;
  if (!transmitting || wasCapture || mode < 4 || replay.oneShot) {
    startReplay(false);
  } else {
    animationEpoch = millis();
    patternDirty = true;
  }
}

static void updatePattern() {
  if (!transmitting || faulted || replay.oneShot) return;

  if (opMode == OP_ARTNET) {
    if (artnet.hasFrameReady()) {
      artnet.consumeFrame(artnetPixels, cfg);
      artnetFrameDirty = true;
      artnetBlackoutApplied = false;
    }
    if (cfg.lossBehavior == LOSS_BLACKOUT && !artnetBlackoutApplied && artnet.dmxPacketsRx > 0) {
      if (millis() - artnet.lastDmxMs >= cfg.lossTimeoutMs) {
        std::memset(artnetPixels, 0, sizeof(artnetPixels));
        artnet.clearBuffer();
        artnetFrameDirty = true;
        artnetBlackoutApplied = true;
      }
    }
    if (artnetFrameDirty) {
      if (queuePixelsBuffer(artnetPixels)) {
        artnetFrameDirty = false;
      }
    }
    return;
  }

  if (selectedMode < 4) return;
  const uint32_t step = animatedPattern(selectedMode) ? ((millis() - animationEpoch) / effectStepMs) : 0;
  if (patternDirty || step != lastQueuedStep) {
    buildPixels(pixels, unsigned(selectedMode), step, patternLevel, serpentine);
    if (queuePixelsBuffer(pixels)) {
      lastQueuedStep = step;
      patternDirty = false;
    }
  }
}

static void onNetworkEvent(arduino_event_id_t event, arduino_event_info_t info) {
  (void)info;
  switch (event) {
    case ARDUINO_EVENT_ETH_START:
      ethStarted = true;
      ETH.setHostname(cfg.shortName);
      ETH.macAddress(ethMac);
      Serial.printf("ETH Started | MAC %s\n", ETH.macAddress().c_str());
      break;
    case ARDUINO_EVENT_ETH_CONNECTED:
      ethConnected = true;
      linkUpMs = millis();
      dhcpFallbackApplied = false;
      Serial.printf("ETH Link UP (%u Mbps, %s)\n", ETH.linkSpeed(),
                    ETH.fullDuplex() ? "Full-Duplex" : "Half-Duplex");
      break;
    case ARDUINO_EVENT_ETH_GOT_IP:
      ethHasIp = true;
      ETH.macAddress(ethMac);
      Serial.printf("ETH IP: %s | Mask: %s | GW: %s\n",
                    ETH.localIP().toString().c_str(),
                    ETH.subnetMask().toString().c_str(),
                    ETH.gatewayIP().toString().c_str());
      break;
    case ARDUINO_EVENT_ETH_LOST_IP:
      ethHasIp = false;
      Serial.println("ETH Lost IP");
      break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
      ethConnected = false;
      ethHasIp = false;
      dhcpFallbackApplied = false;
      Serial.println("ETH Link DOWN");
      break;
    case ARDUINO_EVENT_ETH_STOP:
      ethStarted = false;
      ethConnected = false;
      ethHasIp = false;
      Serial.println("ETH Stopped");
      break;
    default:
      break;
  }
}

static String jsonEscape(const char *s) {
  String out;
  for (size_t i = 0; s && s[i]; ++i) {
    const char c = s[i];
    if (c == '"' || c == '\\') out += '\\';
    if (c >= 0x20) out += c;
  }
  return out;
}

static bool parseUint(const String &text, uint32_t low, uint32_t high, uint32_t &value) {
  if (text.length() == 0 || text.length() > 10) return false;
  uint64_t n = 0;
  for (unsigned i = 0; i < text.length(); ++i) {
    const char c = text[i];
    if (c < '0' || c > '9') return false;
    n = n * 10u + uint64_t(c - '0');
    if (n > high) return false;
  }
  if (n < low) return false;
  value = static_cast<uint32_t>(n);
  return true;
}

static bool saveConfigSafe(const NodeConfig &newCfg, bool rebootAfter) {
  if (!stopReplay()) return false;
  const bool ok = saveNodeConfig(newCfg);
  if (ok) cfg = newCfg;
  if (rebootAfter) {
    pendingReboot = true;
    rebootAtMs = millis() + 300;
    return ok;
  }
  startReplay(false);
  return ok;
}

static void handleApiStatus() {
  portENTER_CRITICAL(&replay.mux);
  const uint32_t cycles = replay.cyclesEncoded;
  const uint32_t generation = replay.activeGeneration;
  portEXIT_CRITICAL(&replay.mux);

  const uint32_t lastAge = artnet.dmxPacketsRx ? (millis() - artnet.lastDmxMs) : 0;
  const bool dhcpActive = cfg.useDhcp && !dhcpFallbackApplied;

  String json = "{";
  json += "\"ethConnected\":" + String(ethConnected ? "true" : "false");
  json += ",\"ethHasIp\":" + String(ethHasIp ? "true" : "false");
  json += ",\"ethSpeed\":" + String(ETH.linkSpeed());
  json += ",\"ethFullDuplex\":" + String(ETH.fullDuplex() ? "true" : "false");
  json += ",\"ip\":\"" + ETH.localIP().toString() + "\"";
  json += ",\"mask\":\"" + ETH.subnetMask().toString() + "\"";
  json += ",\"gw\":\"" + ETH.gatewayIP().toString() + "\"";
  json += ",\"mac\":\"" + ETH.macAddress() + "\"";
  json += ",\"dhcpActive\":" + String(dhcpActive ? "true" : "false");
  json += ",\"dhcpFallbackApplied\":" + String(dhcpFallbackApplied ? "true" : "false");

  json += ",\"opMode\":\"" + String(opMode == OP_ARTNET ? "artnet" : "test") + "\"";
  json += ",\"testPattern\":" + String(selectedMode);
  json += ",\"testBrightness\":" + String(patternLevel);
  json += ",\"testSpeed\":" + String(effectStepMs);

  json += ",\"artnetFps\":" + String(artnet.fps);
  json += ",\"packetsRx\":" + String(artnet.packetsRx);
  json += ",\"dmxPacketsRx\":" + String(artnet.dmxPacketsRx);
  json += ",\"pollRx\":" + String(artnet.pollRx);
  json += ",\"syncRx\":" + String(artnet.syncRx);
  json += ",\"uniPackets\":[" + String(artnet.uniPackets[0]) + "," +
          String(artnet.uniPackets[1]) + "," + String(artnet.uniPackets[2]) + "]";
  json += ",\"lastDmxAgeMs\":" + String(lastAge);

  json += ",\"rmtRunning\":" + String(transmitting ? "true" : "false");
  json += ",\"rmtFaulted\":" + String(faulted ? "true" : "false");
  json += ",\"cycles\":" + String(cycles);
  json += ",\"generation\":" + String(generation);
  json += ",\"heap\":" + String(ESP.getFreeHeap());
  json += ",\"outputPin\":" + String(int(OUTPUT_PIN));

  json += ",\"config\":{";
  json += "\"useDhcp\":" + String(cfg.useDhcp ? "true" : "false");
  json += ",\"dhcpFallbackMs\":" + String(cfg.dhcpFallbackMs);
  json += ",\"staticIp\":\"" + cfg.staticIp.toString() + "\"";
  json += ",\"staticMask\":\"" + cfg.staticMask.toString() + "\"";
  json += ",\"staticGw\":\"" + cfg.staticGw.toString() + "\"";
  json += ",\"net\":" + String(cfg.artnetNet);
  json += ",\"subnet\":" + String(cfg.artnetSubNet);
  json += ",\"startUni\":" + String(cfg.artnetStartUniverse);
  json += ",\"chPerUni\":" + String(cfg.channelsPerUniverse);
  json += ",\"mapping\":" + String(cfg.mappingMode);
  json += ",\"maxLevel\":" + String(cfg.maxLevel);
  json += ",\"lossBehavior\":" + String(cfg.lossBehavior);
  json += ",\"lossTimeoutMs\":" + String(cfg.lossTimeoutMs);
  json += ",\"shortName\":\"" + jsonEscape(cfg.shortName) + "\"";
  json += "}}";

  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", json);
}

static void handleApiMode() {
  if (!web.hasArg("op")) {
    web.send(400, "application/json", "{\"ok\":false,\"error\":\"Chybí parametr op\"}");
    return;
  }
  const String op = web.arg("op");
  if (op == "artnet") {
    switchToArtNetMode();
    web.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  if (op == "test") {
    uint32_t pat = 9, lvl = patternLevel, spd = effectStepMs;
    if (!parseUint(web.arg("pattern"), 0, PATTERN_COUNT - 1, pat) ||
        !parseUint(web.arg("brightness"), 1, RGB_LIMIT, lvl) ||
        !parseUint(web.arg("speed"), 100, 1000, spd)) {
      web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatné parametry testu\"}");
      return;
    }
    switchToTestMode(int(pat), uint8_t(lvl), spd);
    web.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neznámý režim\"}");
}

static void handleApiConfig() {
  NodeConfig next = cfg;
  uint32_t v = 0;

  if (!parseUint(web.arg("net"), 0, 127, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatný Net\"}"); return; }
  next.artnetNet = uint8_t(v);

  if (!parseUint(web.arg("subnet"), 0, 15, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatný Sub-Net\"}"); return; }
  next.artnetSubNet = uint8_t(v);

  if (!parseUint(web.arg("startUni"), 0, 15, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatné Universe\"}"); return; }
  next.artnetStartUniverse = uint8_t(v);

  if (!parseUint(web.arg("chPerUni"), 510, 512, v) || (v != 510 && v != 512)) {
    web.send(400, "application/json", "{\"ok\":false,\"error\":\"Kanály musí být 510 nebo 512\"}"); return;
  }
  next.channelsPerUniverse = uint16_t(v);

  if (!parseUint(web.arg("mapping"), 0, 2, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatné mapování\"}"); return; }
  next.mappingMode = uint8_t(v);

  if (!parseUint(web.arg("maxLevel"), 1, RGB_LIMIT, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Max jas 1..31\"}"); return; }
  next.maxLevel = uint8_t(v);

  if (!parseUint(web.arg("lossBehavior"), 0, 1, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatný výpadek\"}"); return; }
  next.lossBehavior = uint8_t(v);

  if (!parseUint(web.arg("lossTimeoutMs"), 500, 60000, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Timeout 500..60000\"}"); return; }
  next.lossTimeoutMs = v;

  if (!parseUint(web.arg("useDhcp"), 0, 1, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatný režim IP\"}"); return; }
  next.useDhcp = (v == 1);

  if (!parseUint(web.arg("dhcpFallbackMs"), 2000, 60000, v)) { web.send(400, "application/json", "{\"ok\":false,\"error\":\"Fallback 2000..60000\"}"); return; }
  next.dhcpFallbackMs = v;

  IPAddress ip, mask, gw;
  if (!ip.fromString(web.arg("staticIp")) || !mask.fromString(web.arg("staticMask")) || !gw.fromString(web.arg("staticGw"))) {
    web.send(400, "application/json", "{\"ok\":false,\"error\":\"Neplatná IP / maska / brána\"}"); return;
  }
  next.staticIp = ip;
  next.staticMask = mask;
  next.staticGw = gw;

  copyBoundedString(next.shortName, sizeof(next.shortName), web.arg("shortName").c_str(), "HF-ArtNet");
  sanitizeNodeConfig(next);

  const bool netChanged = (next.useDhcp != cfg.useDhcp) ||
                          (next.staticIp != cfg.staticIp) ||
                          (next.staticMask != cfg.staticMask) ||
                          (next.staticGw != cfg.staticGw);

  if (!saveConfigSafe(next, netChanged)) {
    web.send(500, "application/json", "{\"ok\":false,\"error\":\"Uložení do NVS selhalo\"}");
    return;
  }
  if (!netChanged && opMode == OP_ARTNET) {
    artnet.consumeFrame(artnetPixels, cfg);
    artnetFrameDirty = true;
  }
  web.send(200, "application/json", netChanged ? "{\"ok\":true,\"rebooting\":true}" : "{\"ok\":true,\"rebooting\":false}");
}

static void handleApiReset() {
  if (stopReplay()) {
    resetNodeConfig(cfg);
  }
  web.send(200, "application/json", "{\"ok\":true}");
  pendingReboot = true;
  rebootAtMs = millis() + 300;
}

static void handleApiReboot() {
  web.send(200, "application/json", "{\"ok\":true}");
  pendingReboot = true;
  rebootAtMs = millis() + 300;
}

static void setupWebRoutes() {
  web.on("/", HTTP_GET, []() {
    web.sendHeader("Cache-Control", "no-store");
    web.send_P(200, "text/html; charset=utf-8", WEB_UI_HTML);
  });
  web.on("/api/status", HTTP_GET, handleApiStatus);
  web.on("/api/mode", HTTP_POST, handleApiMode);
  web.on("/api/config", HTTP_POST, handleApiConfig);
  web.on("/api/reset", HTTP_POST, handleApiReset);
  web.on("/api/reboot", HTTP_POST, handleApiReboot);
  web.onNotFound([]() { web.send(404, "text/plain", "Nenalezeno"); });
}

static void updateStatusLed() {
  const uint32_t now = millis();
  bool ledOn = false;
  if (faulted) {
    ledOn = ((now / 75u) & 1u) != 0;
  } else if (!ethHasIp) {
    ledOn = ((now / 500u) & 1u) != 0;
  } else if (opMode == OP_ARTNET && artnet.dmxPacketsRx > 0 && (now - artnet.lastDmxMs) < 250u) {
    ledOn = ((now / 100u) & 1u) != 0;
  } else {
    ledOn = true;
  }
  // On-board LED1 on ESP32-C6-BUG (GPIO8) is active-LOW
  digitalWrite(STATUS_LED_PIN, ledOn ? LOW : HIGH);
}

static void printHelp() {
  Serial.println("\n=== Hello Fairy Art-Net 4 Node (ESP32-C6-BUG + ESP32-BUG-ETH) ===");
  Serial.printf("Gate Output: GPIO%d | Status LED: GPIO%d | W5500 SPI: CS=%d IRQ=%d SCK=%d MISO=%d MOSI=%d\n",
                int(OUTPUT_PIN), STATUS_LED_PIN, ETH_CS_PIN, ETH_IRQ_PIN,
                ETH_SPI_SCK_PIN, ETH_SPI_MISO_PIN, ETH_SPI_MOSI_PIN);
  Serial.println("x = Art-Net Live mode | k = Blackout (test #21) | 0..9 = V13 test modes");
  Serial.println("+/- = runtime max RGB level (1..31) | s = stop RMT | r = restart RMT");
  Serial.println("p = status | e = network & Art-Net stats | F = factory reset NVS | ?/h = help");
}

static void printStatus() {
  portENTER_CRITICAL(&replay.mux);
  const uint32_t cycles = replay.cyclesEncoded;
  const uint32_t gen = replay.activeGeneration;
  portEXIT_CRITICAL(&replay.mux);
  Serial.printf("MODE=%s (test=%d %s) | RMT=%s cycles=%lu gen=%lu | maxLvl=%u/31 | heap=%lu\n",
                opMode == OP_ARTNET ? "ARTNET" : "TEST",
                selectedMode, PATTERN_NAMES[selectedMode],
                faulted ? "FAULT" : (transmitting ? "RUN" : "STOP"),
                static_cast<unsigned long>(cycles),
                static_cast<unsigned long>(gen),
                unsigned(cfg.maxLevel),
                static_cast<unsigned long>(ESP.getFreeHeap()));
}

static void printNetStats() {
  Serial.printf("ETH link=%s (%u Mbps) | IP=%s | MAC=%s | DHCP=%s%s\n",
                ethConnected ? "UP" : "DOWN", ETH.linkSpeed(),
                ETH.localIP().toString().c_str(), ETH.macAddress().c_str(),
                cfg.useDhcp ? "ON" : "OFF", dhcpFallbackApplied ? " (fallback)" : "");
  Serial.printf("Art-Net Net=%u SubNet=%u Uni=%u..%u (%u ch/uni) | fps=%lu | rx=%lu dmx=%lu poll=%lu sync=%lu u=[%lu,%lu,%lu]\n",
                cfg.artnetNet, cfg.artnetSubNet, cfg.artnetStartUniverse,
                (cfg.artnetStartUniverse + 2) & 0x0Fu, cfg.channelsPerUniverse,
                static_cast<unsigned long>(artnet.fps),
                static_cast<unsigned long>(artnet.packetsRx),
                static_cast<unsigned long>(artnet.dmxPacketsRx),
                static_cast<unsigned long>(artnet.pollRx),
                static_cast<unsigned long>(artnet.syncRx),
                static_cast<unsigned long>(artnet.uniPackets[0]),
                static_cast<unsigned long>(artnet.uniPackets[1]),
                static_cast<unsigned long>(artnet.uniPackets[2]));
}

static void handleSerial() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == 'x' || c == 'X') {
      switchToArtNetMode();
      Serial.println("Switched to Art-Net Live mode.");
    } else if (c == 'k' || c == 'K') {
      switchToTestMode(21, cfg.maxLevel, 200);
      Serial.println("Blackout active (test pattern 21).");
    } else if (c >= '0' && c <= '9') {
      switchToTestMode(c - '0', cfg.maxLevel, 200);
      Serial.printf("Test mode %d (%s) started.\n", selectedMode, PATTERN_NAMES[selectedMode]);
    } else if (c == 's') {
      if (stopReplay()) Serial.println("RMT stopped at frame boundary.");
    } else if (c == 'r') {
      startReplay(false);
      Serial.println("RMT started.");
    } else if (c == '+' || c == '-') {
      if (c == '+' && cfg.maxLevel < RGB_LIMIT) ++cfg.maxLevel;
      if (c == '-' && cfg.maxLevel > 1) --cfg.maxLevel;
      patternLevel = cfg.maxLevel;
      if (opMode == OP_ARTNET) {
        artnet.consumeFrame(artnetPixels, cfg);
        artnetFrameDirty = true;
      } else {
        patternDirty = true;
      }
      Serial.printf("Runtime max RGB level = %u/31\n", unsigned(cfg.maxLevel));
    } else if (c == 'p') {
      printStatus();
    } else if (c == 'e') {
      printNetStats();
    } else if (c == 'F') {
      Serial.println("Factory reset NVS & rebooting...");
      if (stopReplay()) {
        resetNodeConfig(cfg);
      }
      delay(150);
      ESP.restart();
    } else if (c == '?' || c == 'h') {
      printHelp();
    }
  }
}

void setup() {
  pinMode(int(OUTPUT_PIN), OUTPUT);
  digitalWrite(int(OUTPUT_PIN), LOW);
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, HIGH); // LED off during init

  Serial.begin(115200);
  delay(300);
  Serial.printf("Hello Fairy Art-Net C6-ETH | Build %s %s | Arduino-ESP32 %s | IDF %s\n",
                __DATE__, __TIME__, ESP_ARDUINO_VERSION_STR, esp_get_idf_version());

  // Read NVS BEFORE starting RMT streaming
  loadNodeConfig(cfg);
  patternLevel = cfg.maxLevel;
  std::memset(artnetPixels, 0, sizeof(artnetPixels));

  for (const Capture &c : CAPTURES) {
    if (c.runCount > ramCapacity) ramCapacity = c.runCount;
  }
  bufferA = static_cast<uint16_t *>(heap_caps_malloc(
    ramCapacity * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  bufferB = static_cast<uint16_t *>(heap_caps_malloc(
    ramCapacity * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  replay.runs = bufferA;
  replay.spareRuns = bufferB;
  if (!bufferA || !bufferB) {
    reportError("internal RAM allocation", ESP_ERR_NO_MEM);
    return;
  }

  rmt_tx_channel_config_t rmtCfg = {};
  rmtCfg.gpio_num = OUTPUT_PIN;
  rmtCfg.clk_src = RMT_CLK_SRC_PLL_F80M; // ESP32-C6 uses PLL_F80M (no RMT_CLK_SRC_APB)
  rmtCfg.resolution_hz = RMT_HZ;         // 80 MHz / 2 = 40 MHz exact
  rmtCfg.mem_block_symbols = HW_SYMBOLS;
  rmtCfg.trans_queue_depth = 1;
  rmtCfg.intr_priority = 3;
  esp_err_t e = rmt_new_tx_channel(&rmtCfg, &tx);
  if (e != ESP_OK) { reportError("new RMT channel", e); return; }

  rmt_simple_encoder_config_t ec = {};
  ec.callback = encodeReplay;
  ec.arg = &replay;
  ec.min_chunk_size = 1;
  e = rmt_new_simple_encoder(&ec, &encoder);
  if (e != ESP_OK) { reportError("new RMT encoder", e); return; }

  e = rmt_enable(tx);
  if (e != ESP_OK) { reportError("rmt_enable", e); return; }

  // Initialize Ethernet (W5500 over IDF SPI2_HOST)
  Network.onEvent(onNetworkEvent);
  if (!ETH.begin(ETH_PHY_W5500, ETH_PHY_ADDR, ETH_CS_PIN, ETH_IRQ_PIN, ETH_RST_PIN,
                 SPI2_HOST, ETH_SPI_SCK_PIN, ETH_SPI_MISO_PIN, ETH_SPI_MOSI_PIN,
                 ETH_SPI_FREQ_MHZ)) {
    Serial.println("ERROR: ETH.begin() failed! Check W5500 shield seating.");
  } else if (!cfg.useDhcp) {
    ETH.config(cfg.staticIp, cfg.staticGw, cfg.staticMask);
  }

  setupWebRoutes();

  opMode = OP_ARTNET;
  contextPolicy = true;
  startReplay(false);
  printHelp();
}

void loop() {
  if (pendingReboot && millis() >= rebootAtMs) {
    ESP.restart();
  }

  // DHCP fallback to static Art-Net IP if no DHCP server responds on link
  if (cfg.useDhcp && ethConnected && !ethHasIp && !dhcpFallbackApplied &&
      (millis() - linkUpMs >= cfg.dhcpFallbackMs)) {
    dhcpFallbackApplied = true;
    Serial.printf("DHCP timeout (%lu ms) -> applying fallback IP %s\n",
                  static_cast<unsigned long>(cfg.dhcpFallbackMs),
                  cfg.staticIp.toString().c_str());
    ETH.config(cfg.staticIp, cfg.staticGw, cfg.staticMask);
  }

  // Manage Art-Net UDP & HTTP server with Ethernet IP availability
  if (ethHasIp && !servicesActive) {
    if (artnet.begin()) {
      Serial.printf("Art-Net 4 UDP listening on %s:%u (Net %u SubNet %u Uni %u..%u)\n",
                    ETH.localIP().toString().c_str(), ArtNetNode::ARTNET_PORT,
                    cfg.artnetNet, cfg.artnetSubNet, cfg.artnetStartUniverse,
                    (cfg.artnetStartUniverse + 2) & 0x0Fu);
    } else {
      Serial.println("ERROR: Failed to bind Art-Net UDP port 6454.");
    }
    if (!webStarted) {
      web.begin();
      webStarted = true;
      Serial.printf("Web UI ready: http://%s/\n", ETH.localIP().toString().c_str());
    }
    servicesActive = true;
  } else if (!ethHasIp && servicesActive) {
    artnet.stop();
    servicesActive = false;
  }

  if (servicesActive) {
    artnet.poll(cfg, ETH.localIP(), ethMac, cfg.useDhcp && !dhcpFallbackApplied);
    web.handleClient();
  }

  updatePattern();
  updateStatusLed();
  handleSerial();
  delay(1);
}
