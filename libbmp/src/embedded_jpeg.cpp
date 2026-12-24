#include <algorithm>
#include <limits>
#include <memory>

#include <turbojpeg.h>

#include "embedded_image.hpp"

using namespace Decoder;

namespace {

struct TurboJpegDeleter {
  void operator()(void *aHandle) const { tjDestroy(aHandle); }
};

} // namespace

DecodeError Decoder::decodeJpeg(const uint8_t *aData, size_t aSize,
                                uint32_t aWidth, uint32_t aHeight,
                                BmpDecoder::PixelColor *aPixels) {
  static_assert(sizeof(BmpDecoder::PixelColor) == 4,
                "TurboJPEG writes 4 bytes per pixel");

  // All functions of TurboJPEG return an error if there is no handle
  const std::unique_ptr<void, TurboJpegDeleter> handle(tjInitDecompress());
  // "long" may be shorter than size_t
  const auto size = static_cast<unsigned long>(
      std::min<uint64_t>(aSize, std::numeric_limits<unsigned long>::max()));

  int width = 0;
  int height = 0;
  int subsampling = 0;
  int colorSpace = 0;
  if (tjDecompressHeader3(handle.get(), aData, size, &width, &height,
                          &subsampling, &colorSpace) != 0 ||
      static_cast<uint32_t>(width) != aWidth ||
      static_cast<uint32_t>(height) != aHeight)
    return DecodeError::BadCompressedData;

  const bool isCmyk = colorSpace == TJCS_CMYK || colorSpace == TJCS_YCCK;
  // A small file may have thousands of scans, each of them takes time
  const int flags = TJFLAG_ACCURATEDCT | TJFLAG_LIMITSCANS;
  // Truncated data is an error here too
  if (tjDecompress2(handle.get(), aData, size,
                    reinterpret_cast<unsigned char *>(aPixels), width, 0,
                    height, isCmyk ? TJPF_CMYK : TJPF_RGBA, flags) != 0)
    return DecodeError::BadCompressedData;

  for (size_t i = 0; i < size_t{aWidth} * aHeight; ++i) {
    BmpDecoder::PixelColor &pixel = aPixels[i];
    if (isCmyk) {
      // C, M, Y and K are inverted: 255 means no ink
      const unsigned black = pixel.Alpha;
      const auto channel = [black](uint8_t aValue) {
        return static_cast<uint8_t>((aValue * black + 127) / 255);
      };
      pixel.Red = channel(pixel.Red);
      pixel.Green = channel(pixel.Green);
      pixel.Blue = channel(pixel.Blue);
    }
    pixel.Alpha = 0;
  }

  return DecodeError::None;
}
