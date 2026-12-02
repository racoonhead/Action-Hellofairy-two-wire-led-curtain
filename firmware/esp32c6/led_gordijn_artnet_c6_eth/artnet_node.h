#pragma once

#include <Arduino.h>
#include <NetworkUdp.h>
#include <IPAddress.h>
#include <cstring>
#include <cstdio>
#include "node_config.h"
#include "pixel_patterns.h"

class ArtNetNode {
public:
  static constexpr uint16_t ARTNET_PORT = 6454;
  static constexpr uint16_t OP_POLL = 0x2000;
  static constexpr uint16_t OP_POLL_REPLY = 0x2100;
  static constexpr uint16_t OP_DMX = 0x5000;
  static constexpr uint16_t OP_SYNC = 0x5200;
  static constexpr uint8_t ARTNET_UNIVERSES = 3; // 400 RGB pixels = 1200 channels
  static constexpr size_t TOTAL_RGB_BYTES = PIXEL_COUNT * 3; // 1200

  uint8_t dmxRgb[TOTAL_RGB_BYTES] = {};

  uint32_t packetsRx = 0;
  uint32_t dmxPacketsRx = 0;
  uint32_t pollRx = 0;
  uint32_t syncRx = 0;
  uint32_t uniPackets[ARTNET_UNIVERSES] = {0, 0, 0};
  uint32_t lastDmxMs = 0;
  uint32_t lastSyncMs = 0;
  uint32_t fps = 0;

  bool begin() {
    if (running_) return true;
    if (!udp_.begin(ARTNET_PORT)) {
      return false;
    }
    running_ = true;
    fpsWindowStartMs_ = millis();
    framesInWindow_ = 0;
    fps = 0;
    return true;
  }

  void stop() {
    if (!running_) return;
    udp_.stop();
    running_ = false;
    frameReady_ = false;
    dirtyMask_ = 0;
  }

  bool isRunning() const { return running_; }
  bool hasFrameReady() const { return frameReady_; }

  void clearBuffer() {
    std::memset(dmxRgb, 0, sizeof(dmxRgb));
    dirtyMask_ = 0;
    frameReady_ = false;
  }

  static inline uint16_t basePortAddress(const NodeConfig &cfg) {
    return static_cast<uint16_t>((uint16_t(cfg.artnetNet & 0x7Fu) << 8) |
                                 (uint16_t(cfg.artnetSubNet & 0x0Fu) << 4) |
                                 uint16_t(cfg.artnetStartUniverse & 0x0Fu));
  }

  void poll(const NodeConfig &cfg, IPAddress localIp, const uint8_t mac[6], bool dhcpActive) {
    if (!running_) return;

    const uint32_t now = millis();
    if (now - fpsWindowStartMs_ >= 1000) {
      fps = framesInWindow_;
      framesInWindow_ = 0;
      fpsWindowStartMs_ = now;
    }

    const uint16_t basePort = basePortAddress(cfg);
    uint8_t pkt[540];
    int processed = 0;

    while (processed < 12) {
      const int pktSize = udp_.parsePacket();
      if (pktSize <= 0) break;
      ++processed;

      const int readLen = udp_.read(pkt, sizeof(pkt));
      if (readLen < 10) continue;
      if (std::memcmp(pkt, "Art-Net\0", 8) != 0) continue;

      ++packetsRx;
      const uint16_t opCode = uint16_t(pkt[8]) | (uint16_t(pkt[9]) << 8);

      if (opCode == OP_POLL) {
        ++pollRx;
        sendPollReplies(udp_.remoteIP(), cfg, localIp, mac, dhcpActive);
      } else if (opCode == OP_SYNC) {
        ++syncRx;
        lastSyncMs = now;
        if (dirtyMask_ != 0) {
          frameReady_ = true;
        }
      } else if (opCode == OP_DMX && readLen >= 18) {
        const uint16_t portAddr = (uint16_t(pkt[15] & 0x7Fu) << 8) | uint16_t(pkt[14]);
        if (portAddr < basePort) continue;
        const uint16_t uniIdx = portAddr - basePort;
        if (uniIdx >= ARTNET_UNIVERSES) continue;

        uint16_t dmxLen = (uint16_t(pkt[16]) << 8) | uint16_t(pkt[17]);
        const uint16_t avail = static_cast<uint16_t>(readLen - 18);
        if (dmxLen > avail) dmxLen = avail;
        if (dmxLen == 0) continue;

        const size_t stride = (cfg.channelsPerUniverse == 512) ? 512u : 510u;
        const size_t offset = size_t(uniIdx) * stride;
        if (offset < TOTAL_RGB_BYTES) {
          size_t copyLen = dmxLen;
          if (copyLen > stride) copyLen = stride;
          if (offset + copyLen > TOTAL_RGB_BYTES) copyLen = TOTAL_RGB_BYTES - offset;
          if (copyLen > 0) {
            std::memcpy(dmxRgb + offset, pkt + 18, copyLen);
          }
        }

        ++dmxPacketsRx;
        ++uniPackets[uniIdx];
        lastDmxMs = now;
        if (dirtyMask_ == 0) {
          firstDirtyMs_ = now;
        }
        dirtyMask_ |= uint8_t(1u << uniIdx);
      }
    }

    // Without active ArtSync, commit once the last universe arrives or after a short coalescing window.
    if (dirtyMask_ != 0 && !frameReady_ && (now - lastSyncMs > 4000u)) {
      if ((dirtyMask_ & (1u << (ARTNET_UNIVERSES - 1))) || (now - firstDirtyMs_ >= 8u)) {
        frameReady_ = true;
      }
    }
  }

  void consumeFrame(Pixel *out, const NodeConfig &cfg) {
    frameReady_ = false;
    dirtyMask_ = 0;
    ++framesInWindow_;

    const uint8_t level = cfg.maxLevel;
    for (unsigned i = 0; i < PIXEL_COUNT; ++i) {
      const size_t base = size_t(i) * 3u;
      const Pixel scaled{
        uint8_t((uint16_t(dmxRgb[base + 0]) * level + 127u) / 255u),
        uint8_t((uint16_t(dmxRgb[base + 1]) * level + 127u) / 255u),
        uint8_t((uint16_t(dmxRgb[base + 2]) * level + 127u) / 255u)
      };

      if (cfg.mappingMode == MAP_RAW_WIRE) {
        out[i] = scaled;
      } else if (cfg.mappingMode == MAP_2D_SERPENTINE) {
        const unsigned y = i / 20u;
        const unsigned rawX = i % 20u;
        const unsigned x = (y & 1u) ? (19u - rawX) : rawX;
        out[physicalIndex(x, y)] = scaled;
      } else {
        // MAP_2D_MATRIX: logical row-major (x=0..19 left->right, y=0..19 top->bottom)
        const unsigned y = i / 20u;
        const unsigned x = i % 20u;
        out[physicalIndex(x, y)] = scaled;
      }
    }
  }

private:
  NetworkUDP udp_;
  bool running_ = false;
  bool frameReady_ = false;
  uint8_t dirtyMask_ = 0;
  uint32_t firstDirtyMs_ = 0;
  uint32_t fpsWindowStartMs_ = 0;
  uint32_t framesInWindow_ = 0;

  void sendPollReplies(IPAddress targetIp, const NodeConfig &cfg, IPAddress localIp,
                       const uint8_t mac[6], bool dhcpActive) {
    if (static_cast<uint32_t>(targetIp) == 0u) return;

    const uint16_t basePort = basePortAddress(cfg);
    const uint16_t firstGroup = basePort >> 4; // Net (7b) + SubNet (4b)
    const uint16_t lastPort = basePort + (ARTNET_UNIVERSES - 1);
    const uint16_t lastGroup = lastPort >> 4;

    if (firstGroup == lastGroup) {
      sendSinglePollReply(targetIp, cfg, localIp, mac, dhcpActive,
                          basePort, ARTNET_UNIVERSES, 1);
    } else {
      const uint8_t firstCount = static_cast<uint8_t>(16u - (basePort & 0x0Fu));
      const uint8_t secondCount = static_cast<uint8_t>(ARTNET_UNIVERSES - firstCount);
      sendSinglePollReply(targetIp, cfg, localIp, mac, dhcpActive,
                          basePort, firstCount, 1);
      sendSinglePollReply(targetIp, cfg, localIp, mac, dhcpActive,
                          static_cast<uint16_t>(basePort + firstCount), secondCount, 2);
    }
  }

  void sendSinglePollReply(IPAddress targetIp, const NodeConfig &cfg, IPAddress localIp,
                           const uint8_t mac[6], bool dhcpActive,
                           uint16_t groupBasePort, uint8_t portCount, uint8_t bindIndex) {
    uint8_t reply[239];
    std::memset(reply, 0, sizeof(reply));

    std::memcpy(reply + 0, "Art-Net\0", 8);
    reply[8] = static_cast<uint8_t>(OP_POLL_REPLY & 0xFFu);
    reply[9] = static_cast<uint8_t>((OP_POLL_REPLY >> 8) & 0xFFu);

    for (int i = 0; i < 4; ++i) reply[10 + i] = localIp[i];
    reply[14] = static_cast<uint8_t>(ARTNET_PORT & 0xFFu);
    reply[15] = static_cast<uint8_t>((ARTNET_PORT >> 8) & 0xFFu);
    reply[16] = 1; // VersInfoHi
    reply[17] = 0; // VersInfoLo

    reply[18] = static_cast<uint8_t>((groupBasePort >> 8) & 0x7Fu); // NetSwitch
    reply[19] = static_cast<uint8_t>((groupBasePort >> 4) & 0x0Fu); // SubSwitch
    reply[20] = 0x00; // OemHi
    reply[21] = 0xFF; // OemLo
    reply[22] = 0x00; // UbeaVersion
    reply[23] = 0xE0; // Status1: normal indicators, front-panel programmed

    std::strncpy(reinterpret_cast<char *>(reply + 26), cfg.shortName, 17);
    std::strncpy(reinterpret_cast<char *>(reply + 44), cfg.longName, 63);

    char report[64];
    std::snprintf(report, sizeof(report), "#0001 [%04lu] %s OK fps=%lu dmx=%lu",
                  static_cast<unsigned long>(pollRx % 10000u),
                  cfg.shortName,
                  static_cast<unsigned long>(fps),
                  static_cast<unsigned long>(dmxPacketsRx));
    std::strncpy(reinterpret_cast<char *>(reply + 108), report, 63);

    reply[172] = 0;
    reply[173] = portCount;
    for (uint8_t i = 0; i < portCount && i < 4; ++i) {
      reply[174 + i] = 0x80; // PortTypes: Output DMX512
      reply[182 + i] = 0x80; // GoodOutputA: Data is being transmitted
      reply[190 + i] = static_cast<uint8_t>((groupBasePort + i) & 0x0Fu); // SwOut
    }

    reply[200] = 0x00; // Style: StNode
    std::memcpy(reply + 201, mac, 6);
    for (int i = 0; i < 4; ++i) reply[207 + i] = localIp[i];
    reply[211] = bindIndex;
    reply[212] = static_cast<uint8_t>(0x0Du | (dhcpActive ? 0x02u : 0x00u)); // Status2: Web + DHCP cap + 15-bit Art-Net 4

    udp_.beginPacket(targetIp, ARTNET_PORT);
    udp_.write(reply, sizeof(reply));
    udp_.endPacket();
  }
};
