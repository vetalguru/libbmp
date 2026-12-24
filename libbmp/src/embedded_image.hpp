#ifndef LIBBMP_SRC_EMBEDDED_IMAGE_HPP_
#define LIBBMP_SRC_EMBEDDED_IMAGE_HPP_

#include <cstddef>
#include <cstdint>

#include "bmp_decoder.hpp"

namespace Decoder {

// Decoders of PNG and JPEG images that are stored in BMP files instead of
// pixels. If the library is built without one of them, the function returns
// UnsupportedCompression.
//
// aPixels has aWidth * aHeight items, the size of the embedded image must be
// the same. Rows go from top to bottom.

DecodeError decodePng(const uint8_t *aData, size_t aSize, uint32_t aWidth,
                      uint32_t aHeight, BmpDecoder::PixelColor *aPixels,
                      bool &aHasAlpha);

DecodeError decodeJpeg(const uint8_t *aData, size_t aSize, uint32_t aWidth,
                       uint32_t aHeight, BmpDecoder::PixelColor *aPixels);

} // namespace Decoder

#endif // LIBBMP_SRC_EMBEDDED_IMAGE_HPP_
