#include "bmp_encoder.hpp"

#include <algorithm>
#include <fstream>
#include <map>

using namespace Encoder;

using Decoder::ColorProfile;

namespace {

using Bytes = std::vector<uint8_t>;
using PixelColor = BmpEncoder::PixelColor;

const uint32_t kFileHeaderSize = 14;
const uint32_t kInfoHeaderSize = 40;
const uint32_t kV5HeaderSize = 124;

// With these limits the size of the file always fits into 32 bits
const uint64_t kMaxPixels = uint64_t{1} << 28;
const size_t kMaxProfileSize = size_t{1} << 26;

enum Compression : uint32_t { kRgb = 0, kRle8 = 1, kRle4 = 2, kBitFields = 3 };

void append(Bytes &aBytes, uint32_t aValue, unsigned aCount) {
  for (unsigned i = 0; i < aCount; ++i)
    aBytes.push_back(static_cast<uint8_t>(aValue >> (8 * i)));
}

void append(Bytes &aBytes, const Bytes &aOther) {
  aBytes.insert(aBytes.end(), aOther.begin(), aOther.end());
}

// Rows of pixels are aligned to 4 bytes
void alignRow(Bytes &aBytes) { aBytes.resize((aBytes.size() + 3) / 4 * 4); }

// Fixed point number, values that do not fit are clipped
uint32_t toFixed(double aValue, double aMin, double aMax, double aOne) {
  const double value = std::max(aMin, std::min(aValue, aMax)) * aOne;
  return static_cast<uint32_t>(
      static_cast<int64_t>(value + (value < 0 ? -0.5 : 0.5)));
}

bool isIndexed(const EncodeOptions &aOptions) { return aOptions.bitCount <= 8; }

bool areValid(const EncodeOptions &aOptions) {
  bool canHaveAlpha = false;
  bool canBeRle = false;
  switch (aOptions.bitCount) {
  case 1:
  case 2:
  case 24:
    break;
  case 4:
  case 8:
    canBeRle = !aOptions.isTopDown;
    break;
  case 16:
  case 32:
    canHaveAlpha = true;
    break;
  default:
    return false;
  }
  if ((aOptions.hasAlpha && !canHaveAlpha) || (aOptions.isRle && !canBeRle))
    return false;

  const ColorProfile &profile = aOptions.colorProfile;
  switch (profile.type) {
  case ColorProfile::Type::Embedded:
    return !profile.icc.empty() && profile.icc.size() <= kMaxProfileSize;
  case ColorProfile::Type::Linked:
    return !profile.fileName.empty() &&
           profile.fileName.size() < kMaxProfileSize;
  default:
    return true;
  }
}

// Replaces colors with their numbers in the palette
bool makePalette(const std::vector<PixelColor> &aBitmap, size_t aMaxColors,
                 Bytes &aPalette, Bytes &aIndexes) {
  std::map<uint32_t, uint8_t> colors;
  aIndexes.reserve(aBitmap.size());
  for (const PixelColor &pixel : aBitmap) {
    const uint32_t color = static_cast<uint32_t>(pixel.Red) << 16 |
                           static_cast<uint32_t>(pixel.Green) << 8 | pixel.Blue;
    const auto found = colors.find(color);
    if (found != colors.end()) {
      aIndexes.push_back(found->second);
      continue;
    }
    if (colors.size() == aMaxColors)
      return false;
    const auto index = static_cast<uint8_t>(colors.size());
    colors[color] = index;
    aIndexes.push_back(index);
    append(aPalette, color, 4);
  }
  return true;
}

void writeIndexedRow(const uint8_t *aRow, uint32_t aWidth, unsigned aBits,
                     Bytes &aPixels) {
  unsigned byte = 0;
  unsigned bits = 0;
  for (uint32_t x = 0; x < aWidth; ++x) {
    byte = byte << aBits | aRow[x];
    bits += aBits;
    if (bits == 8) {
      aPixels.push_back(static_cast<uint8_t>(byte));
      byte = 0;
      bits = 0;
    }
  }
  if (bits != 0) // the leftmost pixel is in the high bits
    aPixels.push_back(static_cast<uint8_t>(byte << (8 - bits)));
  alignRow(aPixels);
}

void writeColorRow(const PixelColor *aRow, uint32_t aWidth,
                   const EncodeOptions &aOptions, Bytes &aPixels) {
  const auto scale = [](uint8_t aValue, unsigned aMax) {
    return (aValue * aMax + 127) / 255;
  };

  for (uint32_t x = 0; x < aWidth; ++x) {
    const PixelColor &pixel = aRow[x];
    if (aOptions.bitCount != 16) {
      aPixels.push_back(pixel.Blue);
      aPixels.push_back(pixel.Green);
      aPixels.push_back(pixel.Red);
      if (aOptions.bitCount == 32)
        aPixels.push_back(aOptions.hasAlpha ? pixel.Alpha : uint8_t{0});
    } else if (aOptions.hasAlpha) {
      append(aPixels,
             scale(pixel.Alpha, 15) << 12 | scale(pixel.Red, 15) << 8 |
                 scale(pixel.Green, 15) << 4 | scale(pixel.Blue, 15),
             2);
    } else {
      append(aPixels,
             scale(pixel.Red, 31) << 11 | scale(pixel.Green, 63) << 5 |
                 scale(pixel.Blue, 31),
             2);
    }
  }
  alignRow(aPixels);
}

void writeRleRow(const uint8_t *aRow, uint32_t aWidth, unsigned aBits,
                 Bytes &aPixels) {
  const uint32_t maxLength = 255;
  const uint32_t minRun = 4;     // shorter ones are better in absolute mode
  const uint32_t minLiteral = 3; // the format does not have shorter ones

  // A run repeats one pixel in RLE8 and a pair of pixels in RLE4
  const uint32_t period = aBits == 4 ? 2 : 1;
  const auto runLength = [&](uint32_t aX) {
    const uint32_t end = std::min(aWidth, aX + maxLength);
    uint32_t x = std::min(end, aX + period);
    while (x < end && aRow[x] == aRow[x - period])
      ++x;
    return x - aX;
  };

  for (uint32_t x = 0; x < aWidth;) {
    uint32_t literals = 0;
    while (literals < maxLength && x + literals < aWidth &&
           runLength(x + literals) < minRun)
      ++literals;

    const bool isAbsolute = literals >= minLiteral;
    const uint32_t length = isAbsolute ? literals : runLength(x);
    // Values of pixels, in RLE4 there are two of them in a byte
    Bytes values;
    const uint32_t count = isAbsolute ? length : period;
    for (uint32_t i = 0; i < count; i += period) {
      const uint8_t first = aRow[x + i];
      const uint8_t second = i + 1 < length ? aRow[x + i + 1] : uint8_t{0};
      values.push_back(aBits == 4 ? static_cast<uint8_t>(first << 4 | second)
                                  : first);
    }
    if (isAbsolute) {
      aPixels.push_back(0);
      values.resize((values.size() + 1) / 2 * 2); // 16 bit alignment
    }
    aPixels.push_back(static_cast<uint8_t>(length));
    append(aPixels, values);
    x += length;
  }
}

uint32_t profileTypeValue(ColorProfile::Type aType) {
  switch (aType) {
  case ColorProfile::Type::Calibrated:
    return 0;
  case ColorProfile::Type::Windows:
    return 0x57696E20; // 'Win '
  case ColorProfile::Type::Embedded:
    return 0x4D424544; // 'MBED'
  case ColorProfile::Type::Linked:
    return 0x4C494E4B; // 'LINK'
  default:
    return 0x73524742; // 'sRGB'
  }
}

// Fields of BITMAPV5HEADER after BITMAPINFOHEADER
void appendV5Fields(Bytes &aFile, const Bytes &aMasks,
                    const ColorProfile &aProfile, uint32_t aProfileOffset,
                    uint32_t aProfileSize) {
  const size_t start = aFile.size();
  append(aFile, aMasks);
  aFile.resize(start + 16); // there may be no masks

  append(aFile, profileTypeValue(aProfile.type), 4);
  for (const ColorProfile::Endpoint *endpoint :
       {&aProfile.red, &aProfile.green, &aProfile.blue})
    for (double value : {endpoint->x, endpoint->y, endpoint->z})
      append(aFile, toFixed(value, -2.0, 1.999999999, 1u << 30), 4);
  for (double gamma :
       {aProfile.gammaRed, aProfile.gammaGreen, aProfile.gammaBlue})
    append(aFile, toFixed(gamma, 0.0, 65535.0, 65536.0), 4);

  append(aFile, static_cast<uint32_t>(aProfile.intent), 4);
  append(aFile, aProfileOffset, 4);
  append(aFile, aProfileSize, 4);
  append(aFile, 0, 4);
}

} // namespace

const char *Encoder::toString(EncodeError aError) {
  switch (aError) {
  case EncodeError::None:
    return "no error";
  case EncodeError::BadDimensions:
    return "invalid width or height";
  case EncodeError::BadOptions:
    return "invalid options";
  case EncodeError::TooManyColors:
    return "too many colors for the palette";
  case EncodeError::CannotWriteFile:
    return "cannot write the file";
  }
  return "unknown error";
}

BmpEncoder::BmpEncoder(uint32_t aWidth, uint32_t aHeight) {
  const uint64_t pixels = uint64_t{aWidth} * aHeight;
  // encode() returns an error if the image is empty
  if (pixels <= kMaxPixels) {
    m_width = aWidth;
    m_height = aHeight;
    m_bitmap.resize(static_cast<size_t>(pixels));
  }
}

BmpEncoder::BmpEncoder(const Decoder::BmpDecoder &aImage)
    : BmpEncoder(aImage.width(), aImage.height()) {
  for (uint32_t y = 0; y < m_height; ++y)
    for (uint32_t x = 0; x < m_width; ++x)
      aImage.pixelColor(x, y, m_bitmap[size_t{y} * m_width + x]);

  m_options.hasAlpha = aImage.hasAlpha();
  m_options.bitCount = aImage.hasAlpha() ? 32 : 24;
  m_options.horizontalResolution = aImage.horizontalResolution();
  m_options.verticalResolution = aImage.verticalResolution();
  m_options.colorProfile = aImage.colorProfile();
}

uint32_t BmpEncoder::width() const { return m_width; }

uint32_t BmpEncoder::height() const { return m_height; }

bool BmpEncoder::setPixelColor(uint32_t aX, uint32_t aY,
                               const PixelColor &aPixelColor) {
  if (aX >= m_width || aY >= m_height)
    return false;

  m_bitmap[size_t{aY} * m_width + aX] = aPixelColor;

  return true;
}

EncodeOptions &BmpEncoder::options() { return m_options; }

const EncodeOptions &BmpEncoder::options() const { return m_options; }

EncodeError BmpEncoder::encode(std::vector<uint8_t> &aFile) const {
  if (m_bitmap.empty())
    return EncodeError::BadDimensions;
  if (!areValid(m_options))
    return EncodeError::BadOptions;

  const unsigned bits = m_options.bitCount;

  Bytes palette;
  Bytes indexes;
  if (isIndexed(m_options) &&
      !makePalette(m_bitmap, size_t{1} << bits, palette, indexes))
    return EncodeError::TooManyColors;

  Bytes pixels;
  for (uint32_t i = 0; i < m_height; ++i) {
    const uint32_t y = m_options.isTopDown ? i : m_height - 1 - i;
    const size_t offset = size_t{y} * m_width;
    if (m_options.isRle) {
      writeRleRow(&indexes[offset], m_width, bits, pixels);
      // "End of line" or, after the last row, "end of bitmap"
      pixels.push_back(0);
      pixels.push_back(i + 1 < m_height ? 0 : 1);
    } else if (isIndexed(m_options)) {
      writeIndexedRow(&indexes[offset], m_width, bits, pixels);
    } else {
      writeColorRow(&m_bitmap[offset], m_width, m_options, pixels);
    }
  }

  uint32_t compression = kRgb;
  Bytes masks;
  if (m_options.isRle)
    compression = bits == 4 ? kRle4 : kRle8;
  if (bits == 16 || m_options.hasAlpha) {
    compression = kBitFields;
    const uint32_t rgb565[] = {0xF800, 0x07E0, 0x001F, 0};
    const uint32_t argb4444[] = {0x0F00, 0x00F0, 0x000F, 0xF000};
    const uint32_t argb8888[] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFF000000};
    const uint32_t *values =
        !m_options.hasAlpha ? rgb565 : (bits == 16 ? argb4444 : argb8888);
    for (unsigned i = 0; i < 4; ++i)
      append(masks, values[i], 4);
  }

  const ColorProfile &profile = m_options.colorProfile;
  const bool isV5 =
      m_options.hasAlpha || (profile.type != ColorProfile::Type::None &&
                             profile.type != ColorProfile::Type::Broken);
  Bytes profileData;
  if (profile.type == ColorProfile::Type::Embedded)
    profileData = profile.icc;
  if (profile.type == ColorProfile::Type::Linked) {
    profileData.assign(profile.fileName.begin(), profile.fileName.end());
    profileData.push_back(0);
  }

  if (!isV5 && !masks.empty())
    masks.resize(12); // there is no mask of alpha

  const uint32_t infoSize = isV5 ? kV5HeaderSize : kInfoHeaderSize;
  const auto pixelOffset = static_cast<uint32_t>(
      kFileHeaderSize + infoSize + (isV5 ? 0 : masks.size()) + palette.size());
  const auto pixelsSize = static_cast<uint32_t>(pixels.size());
  const auto profileSize = static_cast<uint32_t>(profileData.size());

  Bytes file{'B', 'M'};
  append(file, pixelOffset + pixelsSize + profileSize, 4);
  append(file, 0, 4);
  append(file, pixelOffset, 4);

  append(file, infoSize, 4);
  append(file, m_width, 4);
  append(file, m_options.isTopDown ? 0 - m_height : m_height, 4);
  append(file, 1, 2);
  append(file, bits, 2);
  append(file, compression, 4);
  append(file, pixelsSize, 4);
  append(file, static_cast<uint32_t>(m_options.horizontalResolution), 4);
  append(file, static_cast<uint32_t>(m_options.verticalResolution), 4);
  append(file, static_cast<uint32_t>(palette.size() / 4), 4);
  append(file, 0, 4);
  if (isV5)
    appendV5Fields(
        file, masks, profile,
        profileSize == 0 ? 0 : pixelOffset + pixelsSize - kFileHeaderSize,
        profileSize);
  else
    append(file, masks);

  append(file, palette);
  append(file, pixels);
  append(file, profileData);
  aFile.swap(file);

  return EncodeError::None;
}

EncodeError BmpEncoder::save(const std::string &aFileName) const {
  Bytes file;
  const EncodeError error = encode(file);
  if (error != EncodeError::None)
    return error;

  std::ofstream stream(aFileName, std::ios::binary);
  stream.write(reinterpret_cast<const char *>(file.data()),
               static_cast<std::streamsize>(file.size()));
  stream.close();

  return stream ? EncodeError::None : EncodeError::CannotWriteFile;
}
