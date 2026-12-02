#pragma once
#include <stdint.h>

// One original sample is 1/12 MHz. RMT runs at APB/2 = 40 MHz.
// Carry the original sample position modulo 3 across ALL cycle boundaries.
// This is exactly round(edge_samples * 10 / 3), differenced at each edge.
// The largest arithmetic operand here is < 65538, so uint32_t suffices.
static inline __attribute__((always_inline)) uint16_t sampleRunToTicks(
    uint16_t samples, uint32_t &phase) {
  const uint32_t before = (phase * 10u + 1u) / 3u;
  const uint32_t endSamples = phase + samples;
  const uint32_t after = (endSamples * 10u + 1u) / 3u;
  phase = endSamples % 3u;
  return static_cast<uint16_t>(after - before);
}
