#ifndef LIBBMP_INCLUDE_BMP_DECODER_HPP_
#define LIBBMP_INCLUDE_BMP_DECODER_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "color_profile.hpp"

namespace Decoder {

enum class DecodeError {
  None,
  CannotReadFile,
  Truncated,              // the data ends before the image does
  BadSignature,           // the file does not start with "BM"
  UnsupportedHeader,      // unknown size of the info header
  BadDimensions,          // width <= 0 or height == 0
  UnsupportedBitCount,    // not one of 1, 2, 4, 8, 16, 24, 32, 64
  UnsupportedCompression, // unknown, does not match the bit count, or JPEG and
                          // PNG if the library is built without them
  BadColorMasks,          // masks are empty, overlap or have gaps
  BadPixelOffset,         // pixels overlap the headers or are outside the file
  BadPalette,             // no palette or it overlaps the pixels
  BadCompressedData,      // wrong codes or pixels outside of the image
  BadBitmapArray,         // broken list of images in an OS/2 bitmap array
  NoSuchImage,            // the file has fewer images
  TooLarge                // the decoded image would take too much memory
};

const char *toString(DecodeError aError);

// Decodes the whole image in the constructor. If decoding fails, isValid() is
// false, error() tells the reason and all other getters, except imageCount(),
// return zeros and an empty profile.
//
// A file has one image with index 0. Only an OS/2 bitmap array can have more.
class BmpDecoder {
public:
  struct PixelColor {
    uint8_t Red{0};
    uint8_t Green{0};
    uint8_t Blue{0};
    uint8_t Alpha{0}; // always 0 if the image has no alpha channel

    PixelColor() = default;
    PixelColor(uint8_t aRed, uint8_t aGreen, uint8_t aBlue, uint8_t aAlpha = 0)
        : Red{aRed}, Green{aGreen}, Blue{aBlue}, Alpha{aAlpha} {}

    bool operator==(const PixelColor &other) const {
      return ((Red == other.Red) && (Green == other.Green) &&
              (Blue == other.Blue) && (Alpha == other.Alpha));
    }
  };

public:
  explicit BmpDecoder(const std::string &aFileName, uint32_t aIndex = 0);
  // Decodes an image from memory. The data is not used after construction.
  BmpDecoder(const uint8_t *aData, size_t aSize, uint32_t aIndex = 0);

  bool isValid() const;
  DecodeError error() const;
  uint32_t imageCount() const;

  uint32_t fileSizeFromHeader() const;
  uint32_t bitOffset() const;

  uint32_t infoStructureSize() const;
  uint32_t width() const;
  uint32_t height() const;
  uint16_t bitCount() const; // usually 0 for embedded JPEG and PNG
  bool hasAlpha() const;

  // Pixels per meter, 0 if it is not specified
  int32_t horizontalResolution() const;
  int32_t verticalResolution() const;

  const ColorProfile &colorProfile() const;

  // aX is a column, aY is a row, (0, 0) is the top left corner.
  // Returns false if the pixel is outside of the image.
  bool pixelColor(const uint32_t aX, const uint32_t aY,
                  PixelColor &aPixelColor) const;

private:
  DecodeError decodeFile(const std::string &aFileName, uint32_t aIndex);
  DecodeError decode(const uint8_t *aData, size_t aSize, uint32_t aIndex);

private:
  uint32_t m_imageCount{0};

  uint32_t m_fileSize{0};
  uint32_t m_bitsOffset{0};

  uint32_t m_infoStructSize{0};
  uint32_t m_width{0};
  uint32_t m_height{0};
  uint16_t m_bitCount{0};
  bool m_hasAlpha{false};
  int32_t m_horizontalResolution{0};
  int32_t m_verticalResolution{0};
  ColorProfile m_colorProfile;

  std::vector<PixelColor> m_bitmap; // rows from top to bottom

  DecodeError m_error;
};

} // namespace Decoder

#endif // LIBBMP_INCLUDE_BMP_DECODER_HPP_
