#ifndef LIBBMP_INCLUDE_BMP_ENCODER_HPP_
#define LIBBMP_INCLUDE_BMP_ENCODER_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "bmp_decoder.hpp"
#include "color_profile.hpp"

namespace Encoder {

enum class EncodeError {
  None,
  BadDimensions, // width or height is 0, or more than 2^28 pixels
  BadOptions,    // a combination of options that the format does not have
  TooManyColors, // more colors than the palette can have
  CannotWriteFile
};

const char *toString(EncodeError aError);

struct EncodeOptions {
  // 1, 2, 4, 8: palette of the colors of the image, 2 is only for Windows CE
  // 16:         5, 6 and 5 bits for red, green and blue, with alpha 4 bits for
  //             each channel
  // 24, 32:     8 bits for each channel
  uint16_t bitCount{24};

  bool hasAlpha{false};  // only for 16 and 32 bits
  bool isRle{false};     // compression, only for 4 and 8 bits
  bool isTopDown{false}; // order of rows, cannot be used with RLE

  // Pixels per meter, 0 if it is not specified
  int32_t horizontalResolution{0};
  int32_t verticalResolution{0};

  Decoder::ColorProfile colorProfile{};
};

// Writes Windows BMP files. The header is BITMAPINFOHEADER, or BITMAPV5HEADER
// if the image has an alpha channel or a color profile.
class BmpEncoder {
public:
  using PixelColor = Decoder::BmpDecoder::PixelColor;

  // All pixels are black
  BmpEncoder(uint32_t aWidth, uint32_t aHeight);
  // Copies pixels, resolution and color profile. The image gets 32 bits per
  // pixel if it has an alpha channel, and 24 if it does not.
  explicit BmpEncoder(const Decoder::BmpDecoder &aImage);

  uint32_t width() const;
  uint32_t height() const;

  // aX is a column, aY is a row, (0, 0) is the top left corner.
  // Returns false if the pixel is outside of the image.
  bool setPixelColor(uint32_t aX, uint32_t aY, const PixelColor &aPixelColor);

  EncodeOptions &options();
  const EncodeOptions &options() const;

  // aFile is not changed in case of an error
  EncodeError encode(std::vector<uint8_t> &aFile) const;
  EncodeError save(const std::string &aFileName) const;

private:
  uint32_t m_width{0};
  uint32_t m_height{0};
  std::vector<PixelColor> m_bitmap; // rows from top to bottom
  EncodeOptions m_options;
};

} // namespace Encoder

#endif // LIBBMP_INCLUDE_BMP_ENCODER_HPP_
