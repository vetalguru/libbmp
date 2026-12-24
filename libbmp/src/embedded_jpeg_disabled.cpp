#include "embedded_image.hpp"

using namespace Decoder;

DecodeError Decoder::decodeJpeg(const uint8_t *, size_t, uint32_t, uint32_t,
                                BmpDecoder::PixelColor *) {
  return DecodeError::UnsupportedCompression;
}
