#include <png.h>

#include "embedded_image.hpp"

using namespace Decoder;

DecodeError Decoder::decodePng(const uint8_t *aData, size_t aSize,
                               uint32_t aWidth, uint32_t aHeight,
                               BmpDecoder::PixelColor *aPixels,
                               bool &aHasAlpha) {
  static_assert(sizeof(BmpDecoder::PixelColor) == 4,
                "libpng writes 4 bytes per pixel");

  png_image image{};
  image.version = PNG_IMAGE_VERSION;

  // libpng frees the image itself in case of an error
  if (png_image_begin_read_from_memory(&image, aData, aSize) == 0)
    return DecodeError::BadCompressedData;
  if (image.width != aWidth || image.height != aHeight) {
    png_image_free(&image);
    return DecodeError::BadCompressedData;
  }

  aHasAlpha = (image.format & PNG_FORMAT_FLAG_ALPHA) != 0;
  image.format = PNG_FORMAT_RGBA;
  // 16 bit images without information about gamma are not linear
  image.flags |= PNG_IMAGE_FLAG_16BIT_sRGB;
  if (png_image_finish_read(&image, nullptr, aPixels, 0, nullptr) == 0)
    return DecodeError::BadCompressedData;

  if (!aHasAlpha)
    for (size_t i = 0; i < size_t{aWidth} * aHeight; ++i)
      aPixels[i].Alpha = 0;

  return DecodeError::None;
}
