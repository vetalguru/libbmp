#include "bmp_decoder.hpp"

#include <algorithm>
#include <fstream>
#include <limits>

using namespace Decoder;

namespace {

using PixelColor = BmpDecoder::PixelColor;

const uint32_t kFileHeaderSize = 14;

// Sizes of the info header, they identify the version of the format
const uint32_t kCoreHeaderSize = 12;     // BITMAPCOREHEADER, OS/2 1.x
const uint32_t kOs2ShortHeaderSize = 16; // OS/2 2.x, the rest is zeros
const uint32_t kInfoHeaderSize = 40;     // BITMAPINFOHEADER
const uint32_t kV2HeaderSize = 52;       // + RGB masks
const uint32_t kV3HeaderSize = 56;       // + alpha mask
const uint32_t kOs2HeaderSize = 64;      // OS/2 2.x
const uint32_t kV4HeaderSize = 108;      // BITMAPV4HEADER
const uint32_t kV5HeaderSize = 124;      // BITMAPV5HEADER

enum Compression : uint32_t {
  kRgb = 0,
  kRle8 = 1,
  kRle4 = 2,
  kBitFields = 3,
  kAlphaBitFields = 6
};

// The size of an RLE image does not depend on the size of the file: several
// bytes may describe gigabytes of pixels. 8192 x 8192 takes 256 MB.
const uint64_t kMaxRlePixels = uint64_t{1} << 26;
const uint64_t kMaxPixels =
    std::numeric_limits<size_t>::max() / sizeof(PixelColor);

// Little-endian access to the file, does not depend on the host byte order.
// Callers check the bounds with has().
class ByteReader {
public:
  ByteReader(const uint8_t *aData, size_t aSize)
      : m_data{aData}, m_size{aSize} {}

  size_t size() const { return m_size; }

  bool has(uint64_t aOffset, uint64_t aCount) const {
    return aOffset <= m_size && aCount <= m_size - aOffset;
  }

  uint8_t u8(size_t aOffset) const { return m_data[aOffset]; }

  uint16_t u16(size_t aOffset) const {
    return static_cast<uint16_t>(little(aOffset, 2));
  }

  uint32_t u32(size_t aOffset) const { return little(aOffset, 4); }

  uint32_t little(size_t aOffset, unsigned aBytes) const {
    uint32_t value = 0;
    for (unsigned i = 0; i < aBytes; ++i)
      value |= static_cast<uint32_t>(m_data[aOffset + i]) << (8 * i);
    return value;
  }

private:
  const uint8_t *m_data;
  size_t m_size;
};

struct Header {
  uint32_t fileSize{0};
  uint32_t pixelOffset{0};
  uint32_t infoSize{0};
  uint32_t width{0};
  uint32_t height{0};
  bool isTopDown{false};
  uint16_t bitCount{0};
  uint32_t compression{kRgb};
  uint32_t colorsUsed{0};

  bool isRle() const { return compression == kRle8 || compression == kRle4; }
  bool hasMasks() const {
    return compression == kBitFields || compression == kAlphaBitFields;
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

DecodeError readHeader(const ByteReader &aReader, Header &aHeader) {
  if (!aReader.has(0, 2))
    return DecodeError::Truncated;
  if (aReader.u8(0) != 'B' || aReader.u8(1) != 'M')
    return DecodeError::BadSignature;
  if (!aReader.has(0, kFileHeaderSize + 4))
    return DecodeError::Truncated;

  aHeader.fileSize = aReader.u32(2);
  aHeader.pixelOffset = aReader.u32(10);
  aHeader.infoSize = aReader.u32(kFileHeaderSize);

  switch (aHeader.infoSize) {
  case kCoreHeaderSize:
  case kOs2ShortHeaderSize:
  case kInfoHeaderSize:
  case kV2HeaderSize:
  case kV3HeaderSize:
  case kOs2HeaderSize:
  case kV4HeaderSize:
  case kV5HeaderSize:
    break;
  default:
    return DecodeError::UnsupportedHeader;
  }

  if (!aReader.has(kFileHeaderSize, aHeader.infoSize))
    return DecodeError::Truncated;

  if (aHeader.infoSize == kCoreHeaderSize) {
    aHeader.width = aReader.u16(18);
    aHeader.height = aReader.u16(20);
    aHeader.bitCount = aReader.u16(24);
  } else {
    aHeader.width = aReader.u32(18);
    aHeader.height = aReader.u32(22);
    aHeader.bitCount = aReader.u16(28);
    // A negative width is invalid, a negative height means that the first row
    // of the file is the top one
    if (aHeader.width > 0x7FFFFFFF)
      return DecodeError::BadDimensions;
    aHeader.isTopDown = aHeader.height > 0x7FFFFFFF;
    if (aHeader.isTopDown)
      aHeader.height = 0 - aHeader.height;
  }

  if (aHeader.infoSize >= kInfoHeaderSize) {
    aHeader.compression = aReader.u32(30);
    aHeader.colorsUsed = aReader.u32(46);
  }

  if (aHeader.width == 0 || aHeader.height == 0)
    return DecodeError::BadDimensions;

  return DecodeError::None;
}

DecodeError checkFormat(const Header &aHeader) {
  const uint16_t bitCount = aHeader.bitCount;

  bool isSupported = false;
  switch (aHeader.compression) {
  case kRgb:
    isSupported = true;
    break;
  case kRle8:
    isSupported = bitCount == 8;
    break;
  case kRle4:
    isSupported = bitCount == 4;
    break;
  case kBitFields:
  case kAlphaBitFields:
    // In OS/2 headers the first of these values means Huffman coding
    isSupported = (bitCount == 16 || bitCount == 32) &&
                  aHeader.infoSize != kOs2HeaderSize;
    break;
  default: // JPEG, PNG and unknown values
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
    return DecodeError::None;
  default:
    return DecodeError::UnsupportedBitCount;
  }
}

// Reads color masks. aHeadersEnd is moved if the masks follow the info header.
DecodeError readChannels(const ByteReader &aReader, const Header &aHeader,
                         uint32_t &aHeadersEnd, Channels &aChannels) {
  uint32_t masks[4] = {0x00FF0000, 0x0000FF00, 0x000000FF, 0};

  if (aHeader.hasMasks()) {
    const uint32_t masksOffset = kFileHeaderSize + kInfoHeaderSize;
    const bool hasAlphaMask = aHeader.compression == kAlphaBitFields ||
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

// Colors that are absent in the file stay black, so any index is valid
DecodeError readPalette(const ByteReader &aReader, const Header &aHeader,
                        uint32_t aOffset, std::vector<PixelColor> &aPalette) {
  const uint32_t entrySize = aHeader.infoSize == kCoreHeaderSize ? 3 : 4;
  const uint32_t maxColors = 1u << aHeader.bitCount;
  // There are files with a short palette and without the number of colors
  const uint32_t available = (aHeader.pixelOffset - aOffset) / entrySize;

  if (available == 0 || aHeader.colorsUsed > available)
    return DecodeError::BadPalette;

  const uint32_t declared =
      aHeader.colorsUsed != 0 ? aHeader.colorsUsed : available;
  const uint32_t count = std::min(declared, maxColors);

  aPalette.resize(maxColors);
  for (uint32_t i = 0; i < count; ++i) {
    const size_t entry = size_t{aOffset} + i * entrySize;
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
                   uint64_t aStride, const std::vector<PixelColor> &aPalette,
                   Canvas &aCanvas) {
  const unsigned bits = aHeader.bitCount;
  const unsigned mask = (1u << bits) - 1;

  for (uint32_t y = 0; y < aHeader.height; ++y) {
    const size_t offset =
        static_cast<size_t>(aHeader.pixelOffset + aStride * y);
    PixelColor *row = aCanvas.row(y);
    for (uint32_t x = 0; x < aHeader.width; ++x) {
      const uint64_t bit = uint64_t{x} * bits;
      const unsigned byte = aReader.u8(offset + static_cast<size_t>(bit / 8));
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
    const size_t offset =
        static_cast<size_t>(aHeader.pixelOffset + aStride * y);
    PixelColor *row = aCanvas.row(y);
    for (uint32_t x = 0; x < aHeader.width; ++x) {
      const uint32_t pixel = aReader.little(offset + size_t{x} * bytes, bytes);
      row[x] = PixelColor{
          aChannels.red.extract(pixel), aChannels.green.extract(pixel),
          aChannels.blue.extract(pixel), aChannels.alpha.extract(pixel)};
    }
  }
}

DecodeError decodeRle(const ByteReader &aReader, const Header &aHeader,
                      const std::vector<PixelColor> &aPalette,
                      Canvas &aCanvas) {
  const bool isRle4 = aHeader.compression == kRle4;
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

    const uint8_t count = aReader.u8(static_cast<size_t>(pos));
    const uint8_t value = aReader.u8(static_cast<size_t>(pos + 1));
    pos += 2;

    if (count > 0) {
      // Encoded mode: repeat one pixel in RLE8 and a pair of pixels in RLE4
      if (count > aHeader.width - x)
        return DecodeError::BadRleData;
      const PixelColor even = aPalette[isRle4 ? value >> 4 : value];
      const PixelColor odd = aPalette[isRle4 ? value & 0x0F : value];
      PixelColor *row = aCanvas.row(y);
      for (unsigned i = 0; i < count; ++i)
        row[x++] = i % 2 == 0 ? even : odd;
    } else if (value == 0) {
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
      const uint8_t dx = aReader.u8(static_cast<size_t>(pos));
      const uint8_t dy = aReader.u8(static_cast<size_t>(pos + 1));
      pos += 2;
      if (dx > aHeader.width - x || dy > aHeader.height - y)
        return DecodeError::BadRleData;
      x += dx;
      y += dy;
    } else {
      // Absolute mode: "value" pixels without compression, 16 bit aligned
      const unsigned bytes = isRle4 ? (value + 1u) / 2 : value;
      if (!aReader.has(pos, bytes))
        return DecodeError::Truncated;
      if (value > aHeader.width - x)
        return DecodeError::BadRleData;
      PixelColor *row = aCanvas.row(y);
      for (unsigned i = 0; i < value; ++i) {
        const size_t offset = static_cast<size_t>(pos) + (isRle4 ? i / 2 : i);
        const unsigned byte = aReader.u8(offset);
        const unsigned index =
            isRle4 ? (i % 2 == 0 ? byte >> 4 : byte & 0x0F) : byte;
        row[x++] = aPalette[index];
      }
      pos += bytes + bytes % 2;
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
  case DecodeError::BadRleData:
    return "invalid RLE data";
  case DecodeError::TooLarge:
    return "the image is too large";
  }
  return "unknown error";
}

BmpDecoder::BmpDecoder(const std::string &aFileName)
    : m_error{decodeFile(aFileName)} {}

BmpDecoder::BmpDecoder(const uint8_t *aData, size_t aSize)
    : m_error{decode(aData, aSize)} {}

bool BmpDecoder::isValid() const { return m_error == DecodeError::None; }

DecodeError BmpDecoder::error() const { return m_error; }

uint32_t BmpDecoder::fileSizeFromHeader() const { return m_fileSize; }

uint32_t BmpDecoder::bitOffset() const { return m_bitsOffset; }

uint32_t BmpDecoder::infoStructureSize() const { return m_infoStructSize; }

uint32_t BmpDecoder::width() const { return m_width; }

uint32_t BmpDecoder::height() const { return m_height; }

uint16_t BmpDecoder::bitCount() const { return m_bitCount; }

bool BmpDecoder::hasAlpha() const { return m_hasAlpha; }

bool BmpDecoder::pixelColor(const uint32_t aX, const uint32_t aY,
                            PixelColor &aPixelColor) const {
  if (aX >= m_width || aY >= m_height)
    return false;

  aPixelColor = m_bitmap[size_t{aY} * m_width + aX];

  return true;
}

DecodeError BmpDecoder::decodeFile(const std::string &aFileName) {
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

  return decode(data.data(), data.size());
}

DecodeError BmpDecoder::decode(const uint8_t *aData, size_t aSize) {
  const ByteReader reader(aData, aSize);

  Header header;
  DecodeError error = readHeader(reader, header);
  if (error != DecodeError::None)
    return error;

  error = checkFormat(header);
  if (error != DecodeError::None)
    return error;

  uint32_t headersEnd = kFileHeaderSize + header.infoSize;
  Channels channels;
  error = readChannels(reader, header, headersEnd, channels);
  if (error != DecodeError::None)
    return error;

  if (header.pixelOffset < headersEnd || header.pixelOffset > reader.size())
    return DecodeError::BadPixelOffset;

  std::vector<PixelColor> palette;
  if (header.bitCount <= 8) {
    error = readPalette(reader, header, headersEnd, palette);
    if (error != DecodeError::None)
      return error;
  }

  // Rows are aligned to 4 bytes
  const uint64_t stride =
      (uint64_t{header.width} * header.bitCount + 31) / 32 * 4;
  if (!header.isRle() &&
      (reader.size() - header.pixelOffset) / stride < header.height)
    return DecodeError::Truncated;

  const uint64_t pixels = uint64_t{header.width} * header.height;
  if (pixels > (header.isRle() ? kMaxRlePixels : kMaxPixels))
    return DecodeError::TooLarge;

  // RLE data may skip pixels, they get the first color of the palette
  std::vector<PixelColor> bitmap(static_cast<size_t>(pixels),
                                 header.isRle() ? palette[0] : PixelColor{});
  Canvas canvas(header, bitmap);

  if (header.isRle()) {
    error = decodeRle(reader, header, palette, canvas);
    if (error != DecodeError::None)
      return error;
  } else if (header.bitCount <= 8) {
    decodeIndexed(reader, header, stride, palette, canvas);
  } else {
    decodeTrueColor(reader, header, stride, channels, canvas);
  }

  m_fileSize = header.fileSize;
  m_bitsOffset = header.pixelOffset;
  m_infoStructSize = header.infoSize;
  m_width = header.width;
  m_height = header.height;
  m_bitCount = header.bitCount;
  m_hasAlpha = channels.hasAlpha;
  m_bitmap.swap(bitmap);

  return DecodeError::None;
}
