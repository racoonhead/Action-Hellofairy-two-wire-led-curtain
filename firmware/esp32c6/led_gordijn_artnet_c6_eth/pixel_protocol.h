#pragma once
#include <stdint.h>
#include <string.h>
#include "pixel_patterns.h"
// Generated from the original mode-2 window; measured HIGH then following LOW.
static constexpr size_t GENERATED_RUN_COUNT = 31702;
struct PayloadBlock { size_t markerRun; size_t pixels; };
static constexpr PayloadBlock PAYLOAD_BLOCKS[] = {{0,400},{19234,259}};
static inline constexpr void encodePixels(uint16_t *dest, const Pixel *pixels,
                                         const uint16_t *source = capture_red_first) {
  for (size_t i = 0; i < GENERATED_RUN_COUNT; ++i) dest[i] = source[i];
  for (const PayloadBlock &block : PAYLOAD_BLOCKS) {
    for (size_t pixel = 0; pixel < block.pixels; ++pixel) {
      const uint8_t channels[] = {pixels[pixel].r,pixels[pixel].g,pixels[pixel].b};
      for (size_t ch = 0; ch < 3; ++ch) for (unsigned bit = 0; bit < 8; ++bit) {
        const bool value = (channels[ch] >> (7-bit)) & 1u;
        const size_t high = block.markerRun + 33 + pixel*48 + ch*16 + bit*2;
        const bool oldValue = dest[high] > 46;
        // Unchanged bits retain their original individual measured widths.
        if (value != oldValue) {
          dest[high] = value ? 59 : 35;
          dest[high+1] = value ? 66 : 28;
        }
      }
    }
  }
}
