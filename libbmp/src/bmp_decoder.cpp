#include "bmp_decoder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>

#include "byte_reader.hpp"
#include "embedded_image.hpp"
#include "huffman.hpp"

using namespace Decoder;

namespace {

using PixelColor = BmpDecoder::PixelColor;

// Colors that are absent in the file stay black, so any index is valid
using Palette = std::array<PixelColor, 256>;

const uint32_t kFileHeaderSize = 14;
const uint32_t kArrayHeaderSize = 14;

// Sizes of the info header, they identify the version of the format
const uint32_t kCoreHeaderSize = 12;   // BITMAPCOREHEADER, OS/2 1.x
const uint32_t kOs2MinHeaderSize = 16; // OS/2 2.x, the rest is zeros
const uint32_t kInfoHeaderSize = 40;   // BITMAPINFOHEADER
const uint32_t kV2HeaderSize = 52;     // + RGB masks
const uint32_t kV3HeaderSize = 56;     // + alpha mask
const uint32_t kOs2HeaderSize = 64;    // OS/2 2.x
const uint32_t kV4HeaderSize = 108;    // BITMAPV4HEADER
const uint32_t kV5HeaderSize = 124;    // BITMAPV5HEADER

enum class Compression {
  None,
  Rle4,
  Rle8,
  Rle24,
  Huffman,
  BitFields,
  AlphaBitFields,
  Jpeg,
  Png,
  Unsupported
};

// The size of a compressed image does not depend on the size of the file:
// several bytes may describe gigabytes of pixels. 8192 x 8192 takes 256 MB.
const uint64_t kMaxCompressedPixels = uint64_t{1} << 26;
const uint64_t kMaxPixels =
    std::numeric_limits<size_t>::max() / sizeof(PixelColor);

struct Header {
  uint32_t fileSize{0};
  uint32_t pixelOffset{0};
  uint64_t infoOffset{0};
  uint32_t infoSize{0};
  uint32_t width{0};
  uint32_t height{0};
  bool isTopDown{false};
  uint16_t bitCount{0};
  Compression compression{Compression::None};
  int32_t horizontalResolution{0};
  int32_t verticalResolution{0};
  uint32_t colorsUsed{0};

  bool isRle() const {
    return compression == Compression::Rle4 ||
           compression == Compression::Rle8 ||
           compression == Compression::Rle24;
  }
  // The file has a whole image of another format instead of pixels
  bool isEmbedded() const {
    return compression == Compression::Jpeg || compression == Compression::Png;
  }
  bool isCompressed() const {
    return isRle() || compression == Compression::Huffman || isEmbedded();
  }
  bool hasMasks() const {
    return compression == Compression::BitFields ||
           compression == Compression::AlphaBitFields;
  }
};

// Extracts one color channel from a 16, 24 or 32 bit pixel
class Channel {
public:
  Channel() = default;

  explicit Channel(uint32_t aMask) : m_mask{aMask} {
    if (aMask != 0)
      while (((aMask >> m_shift) & 1) == 0)
        ++m_shift;
    m_max = aMask >> m_shift;
  }

  // All bits of the mask are adjacent
  bool isSolid() const { return (m_max & (m_max + 1)) == 0; }

  uint8_t extract(uint32_t aPixel) const {
    if (m_max == 0)
      return 0;
    const uint64_t value = (aPixel & m_mask) >> m_shift;
    return static_cast<uint8_t>((value * 255 + m_max / 2) / m_max);
  }

private:
  uint32_t m_mask{0};
  uint32_t m_max{0};
  unsigned m_shift{0};
};

struct Channels {
  Channel red;
  Channel green;
  Channel blue;
  Channel alpha;
  bool hasAlpha{false};
};

// OS/2 2.x allows to cut the header after any of its fields
bool isOs2Header(uint32_t aInfoSize) {
  if (aInfoSize == kInfoHeaderSize || aInfoSize == kV2HeaderSize ||
      aInfoSize == kV3HeaderSize)
    return false;
  return aInfoSize >= kOs2MinHeaderSize && aInfoSize <= kOs2HeaderSize &&
         (aInfoSize % 4 == 0 || aInfoSize == 42 || aInfoSize == 46);
}

bool isSupportedHeader(uint32_t aInfoSize) {
  switch (aInfoSize) {
  case kCoreHeaderSize:
  case kInfoHeaderSize:
  case kV2HeaderSize:
  case kV3HeaderSize:
  case kV4HeaderSize:
  case kV5HeaderSize:
    return true;
  default:
    return isOs2Header(aInfoSize);
  }
}

// The same values mean different things in Windows and OS/2 headers
Compression readCompression(uint32_t aValue, bool aIsOs2) {
  switch (aValue) {
  case 0:
    return Compression::None;
  case 1:
    return Compression::Rle8;
  case 2:
    return Compression::Rle4;
  case 3:
    return aIsOs2 ? Compression::Huffman : Compression::BitFields;
  case 4:
    return aIsOs2 ? Compression::Rle24 : Compression::Jpeg;
  case 5:
    return aIsOs2 ? Compression::Unsupported : Compression::Png;
  case 6:
    return aIsOs2 ? Compression::Unsupported : Compression::AlphaBitFields;
  default:
    return Compression::Unsupported;
  }
}

// Finds the file header of an image. An OS/2 bitmap array is a list of files,
// each of them follows a header with the offset of the next one. A usual file
// has one image.
DecodeError findImage(const ByteReader &aReader, uint32_t aIndex,
                      uint64_t &aOffset, uint32_t &aCount) {
  if (!aReader.has(0, 2))
    return DecodeError::Truncated;

  uint64_t offset = 0;
  if (aReader.u8(0) == 'B' && aReader.u8(1) == 'A') {
    do {
      if (!aReader.has(offset, kArrayHeaderSize) || aReader.u8(offset) != 'B' ||
          aReader.u8(offset + 1) != 'A')
        return DecodeError::BadBitmapArray;
      if (aCount == aIndex)
        aOffset = offset + kArrayHeaderSize;
      ++aCount;

      const uint32_t next = aReader.u32(offset + 6);
      if (next != 0 && next <= offset)
        return DecodeError::BadBitmapArray;
      offset = next;
    } while (offset != 0);
  } else {
    aCount = 1;
  }

  return aIndex < aCount ? DecodeError::None : DecodeError::NoSuchImage;
}

DecodeError readHeader(const ByteReader &aReader, uint64_t aOffset,
                       Header &aHeader) {
  if (!aReader.has(aOffset, 2))
    return DecodeError::Truncated;
  if (aReader.u8(aOffset) != 'B' || aReader.u8(aOffset + 1) != 'M')
    return DecodeError::BadSignature;
  if (!aReader.has(aOffset, kFileHeaderSize + 4))
    return DecodeError::Truncated;

  const uint64_t info = aOffset + kFileHeaderSize;
  aHeader.fileSize = aReader.u32(aOffset + 2);
  aHeader.pixelOffset = aReader.u32(aOffset + 10);
  aHeader.infoOffset = info;
  aHeader.infoSize = aReader.u32(info);

  if (!isSupportedHeader(aHeader.infoSize))
    return DecodeError::UnsupportedHeader;
  if (!aReader.has(info, aHeader.infoSize))
    return DecodeError::Truncated;

  if (aHeader.infoSize == kCoreHeaderSize) {
    aHeader.width = aReader.u16(info + 4);
    aHeader.height = aReader.u16(info + 6);
    aHeader.bitCount = aReader.u16(info + 10);
  } else {
    // Fields after the end of a short header are zeros
    const auto field = [&](uint32_t aFieldOffset) {
      return aFieldOffset + 4 <= aHeader.infoSize
                 ? aReader.u32(info + aFieldOffset)
                 : 0;
    };
    aHeader.width = field(4);
    aHeader.height = field(8);
    aHeader.bitCount = aReader.u16(info + 14);
    aHeader.compression =
        readCompression(field(16), isOs2Header(aHeader.infoSize));
    aHeader.horizontalResolution = static_cast<int32_t>(field(24));
    aHeader.verticalResolution = static_cast<int32_t>(field(28));
    aHeader.colorsUsed = field(32);

    // A negative width is invalid, a negative height means that the first row
    // of the file is the top one
    if (aHeader.width > 0x7FFFFFFF)
      return DecodeError::BadDimensions;
    aHeader.isTopDown = aHeader.height > 0x7FFFFFFF;
    if (aHeader.isTopDown)
      aHeader.height = 0 - aHeader.height;
  }

  if (aHeader.width == 0 || aHeader.height == 0)
    return DecodeError::BadDimensions;

  return DecodeError::None;
}

DecodeError checkFormat(const Header &aHeader) {
  const uint16_t bitCount = aHeader.bitCount;

  // The bit count is usually 0 there, the embedded image has its own one
  if (aHeader.isEmbedded())
    return DecodeError::None;

  bool isSupported = false;
  switch (aHeader.compression) {
  case Compression::None:
    isSupported = true;
    break;
  case Compression::Rle4:
    isSupported = bitCount == 4;
    break;
  case Compression::Rle8:
    isSupported = bitCount == 8;
    break;
  case Compression::Rle24:
    isSupported = bitCount == 24;
    break;
  case Compression::Huffman:
    isSupported = bitCount == 1;
    break;
  case Compression::BitFields:
  case Compression::AlphaBitFields:
    isSupported = bitCount == 16 || bitCount == 32;
    break;
  default: // Compression::Unsupported
    break;
  }
  if (!isSupported)
    return DecodeError::UnsupportedCompression;

  switch (bitCount) {
  case 1:
  case 2: // Windows CE
  case 4:
  case 8:
  case 16:
  case 24:
  case 32:
  case 64: // GDI+
    return DecodeError::None;
  default:
    return DecodeError::UnsupportedBitCount;
  }
}

ColorProfile::Type readProfileType(uint32_t aValue, uint32_t aInfoSize) {
  switch (aValue) {
  case 0:
    return ColorProfile::Type::Calibrated;
  case 0x73524742: // 'sRGB'
    return ColorProfile::Type::Srgb;
  case 0x57696E20: // 'Win '
    return ColorProfile::Type::Windows;
  default:
    break;
  }
  if (aInfoSize == kV5HeaderSize && aValue == 0x4D424544) // 'MBED'
    return ColorProfile::Type::Embedded;
  if (aInfoSize == kV5HeaderSize && aValue == 0x4C494E4B) // 'LINK'
    return ColorProfile::Type::Linked;
  return ColorProfile::Type::None;
}

ColorProfile::Intent readIntent(uint32_t aValue) {
  switch (aValue) {
  case 1:
  case 2:
  case 4:
  case 8:
    return static_cast<ColorProfile::Intent>(aValue);
  default:
    return ColorProfile::Intent::None;
  }
}

// A broken profile does not affect the pixels, so it is not an error
ColorProfile readColorProfile(const ByteReader &aReader,
                              const Header &aHeader) {
  ColorProfile profile;
  if (aHeader.infoSize < kV4HeaderSize)
    return profile;

  const uint64_t info = aHeader.infoOffset;
  profile.type = readProfileType(aReader.u32(info + 56), aHeader.infoSize);
  if (aHeader.infoSize == kV5HeaderSize)
    profile.intent = readIntent(aReader.u32(info + 108));

  if (profile.type == ColorProfile::Type::Calibrated) {
    // Signed numbers with 30 bits after the point
    const auto endpoint = [&](uint64_t aOffset) {
      const auto value = [&](unsigned aIndex) {
        const uint32_t bits = aReader.u32(info + aOffset + aIndex * 4);
        return static_cast<int32_t>(bits) / double{1u << 30};
      };
      return ColorProfile::Endpoint{value(0), value(1), value(2)};
    };
    profile.red = endpoint(60);
    profile.green = endpoint(72);
    profile.blue = endpoint(84);
    // Unsigned numbers with 16 bits after the point
    profile.gammaRed = aReader.u32(info + 96) / 65536.0;
    profile.gammaGreen = aReader.u32(info + 100) / 65536.0;
    profile.gammaBlue = aReader.u32(info + 104) / 65536.0;
    return profile;
  }

  if (profile.type != ColorProfile::Type::Embedded &&
      profile.type != ColorProfile::Type::Linked)
    return profile;

  const uint64_t offset = info + aReader.u32(info + 112);
  const uint32_t size = aReader.u32(info + 116);
  if (size == 0 || !aReader.has(offset, size)) {
    profile.type = ColorProfile::Type::Broken;
    return profile;
  }

  std::vector<uint8_t> data(size);
  for (uint32_t i = 0; i < size; ++i)
    data[i] = aReader.u8(offset + i);
  if (profile.type == ColorProfile::Type::Embedded)
    profile.icc.swap(data);
  else // the name ends with zero
    profile.fileName.assign(data.begin(),
                            std::find(data.begin(), data.end(), 0));
  return profile;
}

// Reads color masks. aHeadersEnd is moved if the masks follow the info header.
DecodeError readChannels(const ByteReader &aReader, const Header &aHeader,
                         uint64_t &aHeadersEnd, Channels &aChannels) {
  uint32_t masks[4] = {0x00FF0000, 0x0000FF00, 0x000000FF, 0};

  if (aHeader.hasMasks()) {
    const uint64_t masksOffset = aHeader.infoOffset + kInfoHeaderSize;
    const bool hasAlphaMask =
        aHeader.compression == Compression::AlphaBitFields ||
        aHeader.infoSize >= kV3HeaderSize;
    const uint32_t count = hasAlphaMask ? 4 : 3;

    if (!aReader.has(masksOffset, count * 4))
      return DecodeError::Truncated;
    for (uint32_t i = 0; i < count; ++i)
      masks[i] = aReader.u32(masksOffset + i * 4);

    aHeadersEnd = std::max(aHeadersEnd, masksOffset + count * 4);

    const uint32_t all = masks[0] | masks[1] | masks[2] | masks[3];
    const uint64_t sum = uint64_t{masks[0]} + masks[1] + masks[2] + masks[3];
    if ((masks[0] | masks[1] | masks[2]) == 0 || sum != all ||
        (aHeader.bitCount == 16 && all > 0xFFFF))
      return DecodeError::BadColorMasks;
  } else if (aHeader.bitCount == 16) {
    masks[0] = 0x7C00;
    masks[1] = 0x03E0;
    masks[2] = 0x001F;
  }

  aChannels.red = Channel{masks[0]};
  aChannels.green = Channel{masks[1]};
  aChannels.blue = Channel{masks[2]};
  aChannels.alpha = Channel{masks[3]};
  aChannels.hasAlpha = masks[3] != 0;

  if (!aChannels.red.isSolid() || !aChannels.green.isSolid() ||
      !aChannels.blue.isSolid() || !aChannels.alpha.isSolid())
    return DecodeError::BadColorMasks;

  return DecodeError::None;
}

DecodeError readPalette(const ByteReader &aReader, const Header &aHeader,
                        uint64_t aOffset, Palette &aPalette) {
  const uint32_t entrySize = aHeader.infoSize == kCoreHeaderSize ? 3 : 4;
  const uint32_t maxColors = 1u << aHeader.bitCount;
  // There are files with a short palette and without the number of colors
  const uint64_t available = (aHeader.pixelOffset - aOffset) / entrySize;

  if (available == 0 || aHeader.colorsUsed > available)
    return DecodeError::BadPalette;

  const uint64_t declared =
      aHeader.colorsUsed != 0 ? aHeader.colorsUsed : available;
  const uint64_t count = std::min<uint64_t>(declared, maxColors);

  for (uint32_t i = 0; i < count; ++i) {
    const uint64_t entry = aOffset + i * entrySize;
    aPalette[i] = PixelColor{aReader.u8(entry + 2), aReader.u8(entry + 1),
                             aReader.u8(entry)};
  }

  return DecodeError::None;
}

// Pixels of the decoded image, rows are addressed in the order of the file
class Canvas {
public:
  Canvas(const Header &aHeader, std::vector<PixelColor> &aBitmap)
      : m_width{aHeader.width}, m_height{aHeader.height},
        m_isTopDown{aHeader.isTopDown}, m_bitmap(aBitmap) {}

  PixelColor *row(uint32_t aFileRow) {
    const size_t y = m_isTopDown ? aFileRow : m_height - 1 - aFileRow;
    return m_bitmap.data() + y * m_width;
  }

private:
  uint32_t m_width;
  uint32_t m_height;
  bool m_isTopDown;
  std::vector<PixelColor> &m_bitmap;
};

void decodeIndexed(const ByteReader &aReader, const Header &aHeader,
                   uint64_t aStride, const Palette &aPalette, Canvas &aCanvas) {
  const unsigned bits = aHeader.bitCount;
  const unsigned mask = (1u << bits) - 1;

  for (uint32_t y = 0; y < aHeader.height; ++y) {
    const uint64_t offset = aHeader.pixelOffset + aStride * y;
    PixelColor *row = aCanvas.row(y);
    for (uint32_t x = 0; x < aHeader.width; ++x) {
      const uint64_t bit = uint64_t{x} * bits;
      const unsigned byte = aReader.u8(offset + bit / 8);
      // The leftmost pixel is in the high bits
      const unsigned shift = 8 - bits - static_cast<unsigned>(bit % 8);
      row[x] = aPalette[(byte >> shift) & mask];
    }
  }
}

void decodeTrueColor(const ByteReader &aReader, const Header &aHeader,
                     uint64_t aStride, const Channels &aChannels,
                     Canvas &aCanvas) {
  const unsigned bytes = aHeader.bitCount / 8;

  for (uint32_t y = 0; y < aHeader.height; ++y) {
    const uint64_t offset = aHeader.pixelOffset + aStride * y;
    PixelColor *row = aCanvas.row(y);
    for (uint32_t x = 0; x < aHeader.width; ++x) {
      const uint32_t pixel =
          aReader.little(offset + uint64_t{x} * bytes, bytes);
      row[x] = PixelColor{
          aChannels.red.extract(pixel), aChannels.green.extract(pixel),
          aChannels.blue.extract(pixel), aChannels.alpha.extract(pixel)};
    }
  }
}

// 64 bits per pixel: linear blue, green, red and alpha, signed fixed point
// numbers with 13 bits after the point. Values outside of 0.0 - 1.0 are
// clipped.
void decodeLinearColor(const ByteReader &aReader, const Header &aHeader,
                       uint64_t aStride, Canvas &aCanvas) {
  const int one = 1 << 13;
  std::vector<uint8_t> srgb(one + 1);
  for (int i = 0; i <= one; ++i) {
    const double value = static_cast<double>(i) / one;
    const double encoded = value <= 0.0031308
                               ? value * 12.92
                               : 1.055 * std::pow(value, 1 / 2.4) - 0.055;
    srgb[static_cast<size_t>(i)] = static_cast<uint8_t>(encoded * 255 + 0.5);
  }

  for (uint32_t y = 0; y < aHeader.height; ++y) {
    PixelColor *row = aCanvas.row(y);
    for (uint32_t x = 0; x < aHeader.width; ++x) {
      const uint64_t offset =
          aHeader.pixelOffset + aStride * y + uint64_t{x} * 8;
      const auto channel = [&](unsigned aIndex) {
        const int value =
            static_cast<int16_t>(aReader.u16(offset + aIndex * 2));
        return static_cast<size_t>(std::min(std::max(value, 0), one));
      };
      row[x] =
          PixelColor{srgb[channel(2)], srgb[channel(1)], srgb[channel(0)],
                     static_cast<uint8_t>((channel(3) * 255 + one / 2) / one)};
    }
  }
}

DecodeError decodeRle(const ByteReader &aReader, const Header &aHeader,
                      const Palette &aPalette, Canvas &aCanvas) {
  const unsigned bits = aHeader.bitCount;

  // A pixel from a sequence of pixels in the file
  const auto pixelAt = [&](uint64_t aOffset, unsigned aIndex) {
    if (bits == 24) {
      const uint64_t offset = aOffset + aIndex * 3;
      return PixelColor{aReader.u8(offset + 2), aReader.u8(offset + 1),
                        aReader.u8(offset)};
    }
    if (bits == 8)
      return aPalette[aReader.u8(aOffset + aIndex)];
    const unsigned byte = aReader.u8(aOffset + aIndex / 2);
    return aPalette[aIndex % 2 == 0 ? byte >> 4 : byte & 0x0F];
  };

  uint64_t pos = aHeader.pixelOffset;
  uint32_t x = 0;
  uint32_t y = 0;

  // Everything after the last row is ignored
  while (y < aHeader.height) {
    if (!aReader.has(pos, 2)) {
      // The "end of bitmap" command is missing, but all pixels are here
      if (y == aHeader.height - 1 && x == aHeader.width)
        break;
      return DecodeError::Truncated;
    }

    const uint8_t count = aReader.u8(pos);
    const uint8_t value = aReader.u8(pos + 1);

    if (count > 0) {
      // Encoded mode: repeat one pixel, in RLE4 a pair of pixels
      const unsigned bytes = bits == 24 ? 3 : 1;
      const unsigned pattern = bits == 4 ? 2 : 1;
      if (!aReader.has(pos + 1, bytes))
        return DecodeError::Truncated;
      if (count > aHeader.width - x)
        return DecodeError::BadCompressedData;
      PixelColor *row = aCanvas.row(y);
      for (unsigned i = 0; i < count; ++i)
        row[x++] = pixelAt(pos + 1, i % pattern);
      pos += 1 + bytes;
      continue;
    }

    pos += 2;
    if (value == 0) {
      // End of line
      x = 0;
      ++y;
    } else if (value == 1) {
      // End of bitmap
      break;
    } else if (value == 2) {
      // Delta: skip some pixels
      if (!aReader.has(pos, 2))
        return DecodeError::Truncated;
      const uint8_t dx = aReader.u8(pos);
      const uint8_t dy = aReader.u8(pos + 1);
      pos += 2;
      if (dx > aHeader.width - x || dy > aHeader.height - y)
        return DecodeError::BadCompressedData;
      x += dx;
      y += dy;
    } else {
      // Absolute mode: "value" pixels without compression, 16 bit aligned
      const unsigned bytes = (value * bits + 7) / 8;
      if (!aReader.has(pos, bytes))
        return DecodeError::Truncated;
      if (value > aHeader.width - x)
        return DecodeError::BadCompressedData;
      PixelColor *row = aCanvas.row(y);
      for (unsigned i = 0; i < value; ++i)
        row[x++] = pixelAt(pos, i);
      pos += bytes + bytes % 2;
    }
  }

  return DecodeError::None;
}

DecodeError decodeHuffman(const ByteReader &aReader, const Header &aHeader,
                          const Palette &aPalette, Canvas &aCanvas) {
  HuffmanReader huffman(aReader, aHeader.pixelOffset);

  for (uint32_t y = 0; y < aHeader.height; ++y) {
    huffman.skipEndOfLine();

    PixelColor *row = aCanvas.row(y);
    bool isBlack = false; // a row begins with a white run, it may be empty
    for (uint32_t x = 0; x < aHeader.width; isBlack = !isBlack) {
      uint32_t length = 0;
      const HuffmanReader::Status status = huffman.readRun(isBlack, length);
      if (status == HuffmanReader::Status::EndOfData)
        return DecodeError::Truncated;
      if (status == HuffmanReader::Status::BadCode ||
          length > aHeader.width - x)
        return DecodeError::BadCompressedData;
      std::fill_n(row + x, length, aPalette[isBlack ? 1 : 0]);
      x += length;
    }
  }

  return DecodeError::None;
}

} // namespace

const char *Decoder::toString(DecodeError aError) {
  switch (aError) {
  case DecodeError::None:
    return "no error";
  case DecodeError::CannotReadFile:
    return "cannot read the file";
  case DecodeError::Truncated:
    return "unexpected end of data";
  case DecodeError::BadSignature:
    return "not a BMP file";
  case DecodeError::UnsupportedHeader:
    return "unsupported info header";
  case DecodeError::BadDimensions:
    return "invalid width or height";
  case DecodeError::UnsupportedBitCount:
    return "unsupported number of bits per pixel";
  case DecodeError::UnsupportedCompression:
    return "unsupported compression";
  case DecodeError::BadColorMasks:
    return "invalid color masks";
  case DecodeError::BadPixelOffset:
    return "invalid offset of pixel data";
  case DecodeError::BadPalette:
    return "invalid palette";
  case DecodeError::BadCompressedData:
    return "invalid compressed data";
  case DecodeError::BadBitmapArray:
    return "invalid bitmap array";
  case DecodeError::NoSuchImage:
    return "no image with this index";
  case DecodeError::TooLarge:
    return "the image is too large";
  }
  return "unknown error";
}

BmpDecoder::BmpDecoder(const std::string &aFileName, uint32_t aIndex)
    : m_error{decodeFile(aFileName, aIndex)} {}

BmpDecoder::BmpDecoder(const uint8_t *aData, size_t aSize, uint32_t aIndex)
    : m_error{decode(aData, aSize, aIndex)} {}

bool BmpDecoder::isValid() const { return m_error == DecodeError::None; }

DecodeError BmpDecoder::error() const { return m_error; }

uint32_t BmpDecoder::imageCount() const { return m_imageCount; }

uint32_t BmpDecoder::fileSizeFromHeader() const { return m_fileSize; }

uint32_t BmpDecoder::bitOffset() const { return m_bitsOffset; }

uint32_t BmpDecoder::infoStructureSize() const { return m_infoStructSize; }

uint32_t BmpDecoder::width() const { return m_width; }

uint32_t BmpDecoder::height() const { return m_height; }

uint16_t BmpDecoder::bitCount() const { return m_bitCount; }

bool BmpDecoder::hasAlpha() const { return m_hasAlpha; }

int32_t BmpDecoder::horizontalResolution() const {
  return m_horizontalResolution;
}

int32_t BmpDecoder::verticalResolution() const { return m_verticalResolution; }

const ColorProfile &BmpDecoder::colorProfile() const { return m_colorProfile; }

bool BmpDecoder::pixelColor(const uint32_t aX, const uint32_t aY,
                            PixelColor &aPixelColor) const {
  if (aX >= m_width || aY >= m_height)
    return false;

  aPixelColor = m_bitmap[size_t{aY} * m_width + aX];

  return true;
}

DecodeError BmpDecoder::decodeFile(const std::string &aFileName,
                                   uint32_t aIndex) {
  std::ifstream stream(aFileName, std::ios::binary);
  if (!stream)
    return DecodeError::CannotReadFile;

  std::vector<uint8_t> data;
  std::vector<char> chunk(64 * 1024);
  do {
    stream.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    data.insert(data.end(), chunk.begin(), chunk.begin() + stream.gcount());
  } while (stream);

  if (stream.bad())
    return DecodeError::CannotReadFile;

  return decode(data.data(), data.size(), aIndex);
}

DecodeError BmpDecoder::decode(const uint8_t *aData, size_t aSize,
                               uint32_t aIndex) {
  const ByteReader reader(aData, aSize);

  uint64_t offset = 0;
  DecodeError error = findImage(reader, aIndex, offset, m_imageCount);
  if (error != DecodeError::None)
    return error;

  Header header;
  error = readHeader(reader, offset, header);
  if (error != DecodeError::None)
    return error;

  error = checkFormat(header);
  if (error != DecodeError::None)
    return error;

  uint64_t headersEnd = header.infoOffset + header.infoSize;
  Channels channels;
  error = readChannels(reader, header, headersEnd, channels);
  if (error != DecodeError::None)
    return error;

  if (header.pixelOffset < headersEnd || header.pixelOffset > reader.size())
    return DecodeError::BadPixelOffset;

  Palette palette;
  if (header.bitCount <= 8 && !header.isEmbedded()) {
    error = readPalette(reader, header, headersEnd, palette);
    if (error != DecodeError::None)
      return error;
  }

  // Rows are aligned to 4 bytes
  const uint64_t stride =
      (uint64_t{header.width} * header.bitCount + 31) / 32 * 4;
  if (!header.isCompressed() &&
      (reader.size() - header.pixelOffset) / stride < header.height)
    return DecodeError::Truncated;

  const uint64_t pixels = uint64_t{header.width} * header.height;
  if (pixels > (header.isCompressed() ? kMaxCompressedPixels : kMaxPixels))
    return DecodeError::TooLarge;

  // RLE data may skip pixels, they get the first color of the palette
  std::vector<PixelColor> bitmap(static_cast<size_t>(pixels), palette[0]);
  Canvas canvas(header, bitmap);
  bool hasAlpha = channels.hasAlpha || header.bitCount == 64;

  const uint8_t *embedded = aData + header.pixelOffset;
  const size_t embeddedSize = aSize - header.pixelOffset;

  if (header.compression == Compression::Png)
    error = decodePng(embedded, embeddedSize, header.width, header.height,
                      bitmap.data(), hasAlpha);
  else if (header.compression == Compression::Jpeg)
    error = decodeJpeg(embedded, embeddedSize, header.width, header.height,
                       bitmap.data());
  else if (header.isRle())
    error = decodeRle(reader, header, palette, canvas);
  else if (header.compression == Compression::Huffman)
    error = decodeHuffman(reader, header, palette, canvas);
  else if (header.bitCount <= 8)
    decodeIndexed(reader, header, stride, palette, canvas);
  else if (header.bitCount == 64)
    decodeLinearColor(reader, header, stride, canvas);
  else
    decodeTrueColor(reader, header, stride, channels, canvas);
  if (error != DecodeError::None)
    return error;

  m_fileSize = header.fileSize;
  m_bitsOffset = header.pixelOffset;
  m_infoStructSize = header.infoSize;
  m_width = header.width;
  m_height = header.height;
  m_bitCount = header.bitCount;
  m_hasAlpha = hasAlpha;
  m_horizontalResolution = header.horizontalResolution;
  m_verticalResolution = header.verticalResolution;
  m_colorProfile = readColorProfile(reader, header);
  m_bitmap.swap(bitmap);

  return DecodeError::None;
}
