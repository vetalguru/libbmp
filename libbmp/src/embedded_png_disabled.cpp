#include "embedded_image.hpp"

using namespace Decoder;

DecodeError Decoder::decodePng(const uint8_t *, size_t, uint32_t, uint32_t,
                               BmpDecoder::PixelColor *, bool &) {
  return DecodeError::UnsupportedCompression;
}
