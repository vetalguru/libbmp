#ifndef LIBBMP_TESTS_PIXEL_HASH_HPP_
#define LIBBMP_TESTS_PIXEL_HASH_HPP_

#include <cstdint>

#include "bmp_decoder.hpp"

// FNV-1a over RGBA bytes of all pixels, row by row from the top left corner
inline uint64_t pixelHash(const Decoder::BmpDecoder &aBmp) {
  uint64_t hash = 0xCBF29CE484222325;
  for (uint32_t y = 0; y < aBmp.height(); ++y) {
    for (uint32_t x = 0; x < aBmp.width(); ++x) {
      Decoder::BmpDecoder::PixelColor color;
      aBmp.pixelColor(x, y, color);
      for (uint8_t byte : {color.Red, color.Green, color.Blue, color.Alpha})
        hash = (hash ^ byte) * 0x100000001B3;
    }
  }
  return hash;
}

#endif // LIBBMP_TESTS_PIXEL_HASH_HPP_
