#include <gtest/gtest.h>

#include <cstdint>
#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "bmp_decoder.hpp"

using Decoder::BmpDecoder;
using Decoder::DecodeError;
using Bytes = std::vector<uint8_t>;
using Color = BmpDecoder::PixelColor;

namespace {

const Color kBlack{0, 0, 0};
const Color kRed{255, 0, 0};
const Color kGreen{0, 255, 0};
const Color kBlue{0, 0, 255};
const Color kWhite{255, 255, 255};

// Palette of RLE and indexed images in the tests
const Bytes kPalette{0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 0}; // R, G, B

void append(Bytes &aBytes, uint32_t aValue, unsigned aCount) {
  for (unsigned i = 0; i < aCount; ++i)
    aBytes.push_back(static_cast<uint8_t>(aValue >> (8 * i)));
}

// Builds a BMP file in memory. Default values describe a valid 24 bit image
// except for its size and pixels.
struct Bmp {
  uint32_t infoSize{40};
  int32_t width{1};
  int32_t height{1};
  uint16_t bitCount{24};
  uint32_t compression{0};
  uint32_t colorsUsed{0};
  Bytes masks{};   // for headers of 52 bytes and more they are a part of it
  Bytes palette{}; // B, G, R, 0
  Bytes pixels{};
  int pixelOffsetDelta{0};

  Bytes build() const {
    Bytes info;
    append(info, infoSize, 4);
    if (infoSize == 12) {
      append(info, static_cast<uint32_t>(width), 2);
      append(info, static_cast<uint32_t>(height), 2);
      append(info, 1, 2);
      append(info, bitCount, 2);
    } else {
      append(info, static_cast<uint32_t>(width), 4);
      append(info, static_cast<uint32_t>(height), 4);
      append(info, 1, 2);
      append(info, bitCount, 2);
    }
    if (infoSize >= 40) {
      append(info, compression, 4);
      info.resize(info.size() + 12); // size of image and resolution
      append(info, colorsUsed, 4);
      append(info, 0, 4);
    }
    info.insert(info.end(), masks.begin(), masks.end());
    if (info.size() < infoSize)
      info.resize(infoSize);
    info.insert(info.end(), palette.begin(), palette.end());

    const auto offset = static_cast<uint32_t>(14 + info.size());
    Bytes file{'B', 'M'};
    append(file, offset + static_cast<uint32_t>(pixels.size()), 4);
    append(file, 0, 4);
    append(file, offset + static_cast<uint32_t>(pixelOffsetDelta), 4);
    file.insert(file.end(), info.begin(), info.end());
    file.insert(file.end(), pixels.begin(), pixels.end());
    return file;
  }

  BmpDecoder decode() const {
    const Bytes file = build();
    return BmpDecoder(file.data(), file.size());
  }
};

Bytes masks(std::initializer_list<uint32_t> aMasks) {
  Bytes bytes;
  for (uint32_t mask : aMasks)
    append(bytes, mask, 4);
  return bytes;
}

Bmp rle8(int32_t aWidth, int32_t aHeight, Bytes aPixels) {
  Bmp bmp;
  bmp.width = aWidth;
  bmp.height = aHeight;
  bmp.bitCount = 8;
  bmp.compression = 1;
  bmp.palette = kPalette;
  bmp.pixels = std::move(aPixels);
  return bmp;
}

Bmp rle4(int32_t aWidth, int32_t aHeight, Bytes aPixels) {
  Bmp bmp = rle8(aWidth, aHeight, std::move(aPixels));
  bmp.bitCount = 4;
  bmp.compression = 2;
  return bmp;
}

Color at(const BmpDecoder &aBmp, uint32_t aX, uint32_t aY) {
  Color color{1, 2, 3, 4};
  EXPECT_TRUE(aBmp.pixelColor(aX, aY, color)) << aX << ", " << aY;
  return color;
}

void expectError(DecodeError aExpected, const BmpDecoder &aBmp) {
  EXPECT_FALSE(aBmp.isValid());
  EXPECT_STREQ(toString(aExpected), toString(aBmp.error()));
}

// Pixels of the image from left to right and from top to bottom
void expectPixels(const std::vector<Color> &aExpected, const BmpDecoder &aBmp) {
  ASSERT_STREQ("no error", toString(aBmp.error()));
  ASSERT_EQ(aExpected.size(), size_t{aBmp.width()} * aBmp.height());
  for (uint32_t i = 0; i < aExpected.size(); ++i)
    EXPECT_TRUE(aExpected[i] == at(aBmp, i % aBmp.width(), i / aBmp.width()))
        << "pixel " << i;
}

} // namespace

// Getters

TEST(PixelColor, Equality) {
  EXPECT_TRUE(Color(1, 2, 3, 4) == Color(1, 2, 3, 4));
  EXPECT_FALSE(Color(1, 2, 3, 4) == Color(0, 2, 3, 4));
  EXPECT_FALSE(Color(1, 2, 3, 4) == Color(1, 0, 3, 4));
  EXPECT_FALSE(Color(1, 2, 3, 4) == Color(1, 2, 0, 4));
  EXPECT_FALSE(Color(1, 2, 3, 4) == Color(1, 2, 3, 0));
}

TEST(DecodeError, EveryErrorHasItsOwnText) {
  std::set<std::string> texts;
  for (int i = 0; i <= static_cast<int>(DecodeError::TooLarge) + 1; ++i)
    texts.insert(toString(static_cast<DecodeError>(i)));

  // One more text is for values outside of the enum
  EXPECT_EQ(static_cast<size_t>(DecodeError::TooLarge) + 2, texts.size());
  EXPECT_EQ(1u, texts.count("unknown error"));
}

TEST(BmpDecoder, Getters) {
  Bmp bmp;
  bmp.width = 3;
  bmp.height = 2;
  bmp.pixels.resize(24);
  const BmpDecoder decoder = bmp.decode();

  EXPECT_TRUE(decoder.isValid());
  EXPECT_EQ(DecodeError::None, decoder.error());
  EXPECT_EQ(78u, decoder.fileSizeFromHeader());
  EXPECT_EQ(54u, decoder.bitOffset());
  EXPECT_EQ(40u, decoder.infoStructureSize());
  EXPECT_EQ(3u, decoder.width());
  EXPECT_EQ(2u, decoder.height());
  EXPECT_EQ(24u, decoder.bitCount());
  EXPECT_FALSE(decoder.hasAlpha());
}

TEST(BmpDecoder, InvalidImageReturnsZeros) {
  const BmpDecoder decoder(nullptr, 0);

  EXPECT_FALSE(decoder.isValid());
  EXPECT_EQ(DecodeError::Truncated, decoder.error());
  EXPECT_EQ(0u, decoder.fileSizeFromHeader());
  EXPECT_EQ(0u, decoder.bitOffset());
  EXPECT_EQ(0u, decoder.infoStructureSize());
  EXPECT_EQ(0u, decoder.width());
  EXPECT_EQ(0u, decoder.height());
  EXPECT_EQ(0u, decoder.bitCount());
  EXPECT_FALSE(decoder.hasAlpha());

  Color color{1, 2, 3, 4};
  EXPECT_FALSE(decoder.pixelColor(0, 0, color));
  EXPECT_TRUE(Color(1, 2, 3, 4) == color);
}

TEST(BmpDecoder, PixelOutsideOfImage) {
  Bmp bmp;
  bmp.width = 2;
  bmp.pixels.resize(8);
  const BmpDecoder decoder = bmp.decode();

  Color color;
  EXPECT_TRUE(decoder.pixelColor(1, 0, color));
  EXPECT_FALSE(decoder.pixelColor(2, 0, color));
  EXPECT_FALSE(decoder.pixelColor(0, 1, color));
}

// Files

TEST(BmpDecoder, CannotOpenFile) {
  expectError(DecodeError::CannotReadFile, BmpDecoder(std::string{}));
  expectError(DecodeError::CannotReadFile, BmpDecoder("no/such/file.bmp"));
}

TEST(BmpDecoder, DirectoryInsteadOfFile) {
  EXPECT_FALSE(BmpDecoder(".").isValid());
}

// Order of pixels

TEST(BmpDecoder, NotSquareBottomUp) {
  Bmp bmp;
  bmp.width = 3;
  bmp.height = 2;
  bmp.pixels = {255, 0, 0,   0, 0,   0, 255, 255, 255, 0, 0, 0,  // B, K, W
                0,   0, 255, 0, 255, 0, 0,   0,   0,   0, 0, 0}; // R, G, K
  expectPixels({kRed, kGreen, kBlack, kBlue, kBlack, kWhite}, bmp.decode());
}

TEST(BmpDecoder, NotSquareTopDown) {
  Bmp bmp;
  bmp.width = 1;
  bmp.height = -3;
  bmp.pixels = {0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 0};
  const BmpDecoder decoder = bmp.decode();
  EXPECT_EQ(3u, decoder.height());
  expectPixels({kRed, kGreen, kBlue}, decoder);
}

TEST(BmpDecoder, RowWithoutPadding) {
  Bmp bmp;
  bmp.width = 4;
  bmp.height = 2;
  bmp.pixels = {0, 0,   255, 0, 0,   255, 0, 0,   255, 0, 0,   255,
                0, 255, 0,   0, 255, 0,   0, 255, 0,   0, 255, 0};
  expectPixels({kGreen, kGreen, kGreen, kGreen, kRed, kRed, kRed, kRed},
               bmp.decode());
}

// Bit counts

TEST(BmpDecoder, Indexed) {
  Bmp bmp;
  bmp.palette = kPalette;
  bmp.palette.resize(16);
  bmp.width = 3;

  bmp.bitCount = 1;
  bmp.palette.resize(8);
  bmp.pixels = {0xA0, 0, 0, 0};
  expectPixels({kGreen, kRed, kGreen}, bmp.decode());

  bmp.palette = kPalette;
  bmp.bitCount = 2;
  bmp.pixels = {0x18, 0, 0, 0};
  expectPixels({kRed, kGreen, kBlue}, bmp.decode());

  bmp.bitCount = 4;
  bmp.pixels = {0x01, 0x20, 0, 0};
  expectPixels({kRed, kGreen, kBlue}, bmp.decode());

  bmp.bitCount = 8;
  bmp.pixels = {0, 1, 2, 0};
  expectPixels({kRed, kGreen, kBlue}, bmp.decode());
}

TEST(BmpDecoder, Rgb555) {
  Bmp bmp;
  bmp.bitCount = 16;
  bmp.width = 4;
  bmp.pixels = {0x00, 0x7C, 0xE0, 0x03, 0x1F, 0x00, 0xFF, 0x7F};
  expectPixels({kRed, kGreen, kBlue, kWhite}, bmp.decode());
}

TEST(BmpDecoder, Rgb32IgnoresUnusedByte) {
  Bmp bmp;
  bmp.bitCount = 32;
  bmp.width = 2;
  bmp.pixels = {0, 0, 255, 77, 255, 0, 0, 0};
  const BmpDecoder decoder = bmp.decode();
  EXPECT_FALSE(decoder.hasAlpha());
  expectPixels({kRed, kBlue}, decoder);
}

TEST(BmpDecoder, UnsupportedBitCount) {
  const uint16_t bitCounts[] = {0, 3, 5, 7, 9, 15, 17, 31, 33, 64, 65535};
  for (uint16_t bitCount : bitCounts) {
    Bmp bmp;
    bmp.bitCount = bitCount;
    bmp.pixels.resize(64);
    expectError(DecodeError::UnsupportedBitCount, bmp.decode());
  }
}

// Color masks

TEST(BmpDecoder, Masks565) {
  Bmp bmp;
  bmp.bitCount = 16;
  bmp.compression = 3;
  bmp.masks = masks({0xF800, 0x07E0, 0x001F});
  bmp.width = 4;
  bmp.pixels = {0x00, 0xF8, 0xE0, 0x07, 0x1F, 0x00, 0x00, 0x84};
  expectPixels({kRed, kGreen, kBlue, Color{132, 130, 0}}, bmp.decode());
}

TEST(BmpDecoder, MasksWithAlpha) {
  Bmp bmp;
  bmp.bitCount = 32;
  bmp.masks = masks({0xFF, 0xFF00, 0xFF0000, 0xFF000000});
  bmp.pixels = {10, 20, 30, 40};

  const std::pair<uint32_t, uint32_t> kinds[] = {
      {40, 6}, {56, 3}, {56, 6}, {108, 3}, {124, 3}}; // header, compression
  for (const auto &kind : kinds) {
    bmp.infoSize = kind.first;
    bmp.compression = kind.second;
    const BmpDecoder decoder = bmp.decode();
    EXPECT_TRUE(decoder.hasAlpha());
    expectPixels({Color{10, 20, 30, 40}}, decoder);
  }
}

TEST(BmpDecoder, MasksWithoutAlpha) {
  Bmp bmp;
  bmp.bitCount = 32;
  bmp.compression = 3;
  bmp.masks = masks({0xFF, 0xFF00, 0xFF0000});
  bmp.pixels = {10, 20, 30, 40};

  const uint32_t infoSizes[] = {40, 52, 56, 108, 124};
  for (uint32_t infoSize : infoSizes) {
    bmp.infoSize = infoSize;
    const BmpDecoder decoder = bmp.decode();
    EXPECT_FALSE(decoder.hasAlpha());
    expectPixels({Color{10, 20, 30}}, decoder);
  }
}

TEST(BmpDecoder, MasksOfDifferentWidth) {
  Bmp bmp;
  bmp.bitCount = 32;
  bmp.compression = 3;
  bmp.masks = masks({0x80000000, 0x7FFFFFFF, 0}); // 1, 31 and 0 bits
  bmp.width = 2;
  bmp.pixels = {0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x40};
  expectPixels({Color{255, 255, 0}, Color{0, 128, 0}}, bmp.decode());

  bmp.masks = masks({0xFFFFFFFF, 0, 0});
  expectPixels({kRed, Color{64, 0, 0}}, bmp.decode());
}

TEST(BmpDecoder, BadMasks) {
  Bmp bmp;
  bmp.compression = 6;
  bmp.pixels.resize(4);

  bmp.bitCount = 32;
  const std::vector<Bytes> bad{
      masks({0, 0, 0, 0}),               // empty
      masks({0, 0, 0, 0xFF}),            // only alpha
      masks({0xFF, 0xFF, 0xFF00, 0}),    // overlap
      masks({0xFF, 0xFF00, 0, 0xFF}),    // overlap with alpha
      masks({0x05, 0xFF00, 0, 0}),       // gap in red
      masks({0xFF, 0x0500, 0, 0}),       // gap in green
      masks({0xFF, 0xFF00, 0x50000, 0}), // gap in blue
      masks({0xFF, 0xFF00, 0, 0x50000})  // gap in alpha
  };
  for (const Bytes &value : bad) {
    bmp.masks = value;
    expectError(DecodeError::BadColorMasks, bmp.decode());
  }

  bmp.bitCount = 16;
  bmp.masks = masks({0xFF0000, 0xFF00, 0xFF, 0}); // more than 16 bits
  expectError(DecodeError::BadColorMasks, bmp.decode());
}

// Compression

TEST(BmpDecoder, UnsupportedCompression) {
  const std::pair<uint32_t, uint16_t> kinds[] = {
      {1, 4},  {1, 24}, {2, 8}, {2, 1},  {3, 8},    {3, 24},
      {6, 24}, {4, 0},  {5, 0}, {7, 24}, {1000, 24}}; // compression, bits
  for (const auto &kind : kinds) {
    Bmp bmp;
    bmp.compression = kind.first;
    bmp.bitCount = kind.second;
    bmp.pixels.resize(64);
    expectError(DecodeError::UnsupportedCompression, bmp.decode());
  }
}

TEST(BmpDecoder, Os2HuffmanIsNotBitFields) {
  Bmp bmp;
  bmp.infoSize = 64;
  bmp.compression = 3;
  bmp.bitCount = 16;
  bmp.pixels.resize(4);
  expectError(DecodeError::UnsupportedCompression, bmp.decode());
}

// Headers

TEST(BmpDecoder, Signature) {
  Bmp bmp;
  bmp.pixels.resize(4);
  Bytes file = bmp.build();
  EXPECT_TRUE(BmpDecoder(file.data(), file.size()).isValid());

  file[1] = 'm';
  expectError(DecodeError::BadSignature, BmpDecoder(file.data(), file.size()));
  file[0] = 'b';
  file[1] = 'M';
  expectError(DecodeError::BadSignature, BmpDecoder(file.data(), file.size()));
}

TEST(BmpDecoder, HeaderSizes) {
  const std::set<uint32_t> supported{12, 16, 40, 52, 56, 64, 108, 124};
  for (uint32_t infoSize = 0; infoSize < 200; ++infoSize) {
    Bmp bmp;
    bmp.infoSize = infoSize;
    bmp.pixels = {0, 0, 255, 0};
    const BmpDecoder decoder = bmp.decode();
    if (supported.count(infoSize) != 0)
      expectPixels({kRed}, decoder);
    else
      expectError(DecodeError::UnsupportedHeader, decoder);
  }
}

TEST(BmpDecoder, BadDimensions) {
  const std::pair<int32_t, int32_t> sizes[] = {
      {0, 1}, {1, 0}, {0, 0}, {-1, 1}, {INT32_MIN, 1}};
  for (const auto &size : sizes) {
    Bmp bmp;
    bmp.width = size.first;
    bmp.height = size.second;
    bmp.pixels.resize(4);
    expectError(DecodeError::BadDimensions, bmp.decode());
  }
}

TEST(BmpDecoder, HugeDimensions) {
  const std::pair<int32_t, int32_t> sizes[] = {{INT32_MAX, INT32_MAX},
                                               {INT32_MAX, INT32_MIN},
                                               {1, INT32_MIN},
                                               {INT32_MAX, 1},
                                               {65536, 65536}};
  for (const auto &size : sizes) {
    Bmp bmp;
    bmp.width = size.first;
    bmp.height = size.second;
    bmp.bitCount = 32;
    bmp.pixels.resize(64);
    expectError(DecodeError::Truncated, bmp.decode());

    // RLE does not need a big file for a big image
    expectError(DecodeError::TooLarge,
                rle8(size.first, size.second, {0, 1}).decode());
  }
}

TEST(BmpDecoder, PixelOffset) {
  Bmp bmp;
  bmp.pixels = {0, 0, 255, 0};

  // Unused bytes before the pixels
  bmp.pixels.insert(bmp.pixels.begin(), 10, 0xEE);
  bmp.pixelOffsetDelta = 10;
  expectPixels({kRed}, bmp.decode());

  bmp.pixelOffsetDelta = -1; // inside of the header
  expectError(DecodeError::BadPixelOffset, bmp.decode());
  bmp.pixelOffsetDelta = 14; // the end of the file
  expectError(DecodeError::Truncated, bmp.decode());
  bmp.pixelOffsetDelta = 15; // outside of the file
  expectError(DecodeError::BadPixelOffset, bmp.decode());
}

TEST(BmpDecoder, PixelsOverlapMasks) {
  Bmp bmp;
  bmp.bitCount = 16;
  bmp.compression = 3;
  bmp.masks = masks({0xF800, 0x07E0, 0x001F});
  bmp.pixels.resize(4);
  bmp.pixelOffsetDelta = -12;
  expectError(DecodeError::BadPixelOffset, bmp.decode());
}

// Palette

TEST(BmpDecoder, PaletteSizes) {
  Bmp bmp;
  bmp.bitCount = 1;
  bmp.width = 2;
  bmp.pixels = {0x40, 0, 0, 0};

  expectError(DecodeError::BadPalette, bmp.decode()); // no palette

  bmp.palette = {0, 0, 255, 0}; // absent colors are black
  expectPixels({kRed, kBlack}, bmp.decode());

  bmp.colorsUsed = 2; // more than there are in the file
  expectError(DecodeError::BadPalette, bmp.decode());

  bmp.palette = kPalette; // larger than needed
  bmp.colorsUsed = 3;
  expectPixels({kRed, kGreen}, bmp.decode());

  bmp.colorsUsed = 1; // smaller than there are in the file
  expectPixels({kRed, kBlack}, bmp.decode());
}

TEST(BmpDecoder, CoreHeaderPaletteHasThreeBytes) {
  Bmp bmp;
  bmp.infoSize = 12;
  bmp.bitCount = 1;
  bmp.width = 2;
  bmp.palette = {0, 0, 255, 255, 0, 0};
  bmp.pixels = {0x40, 0, 0, 0};
  expectPixels({kRed, kBlue}, bmp.decode());
}

// RLE

TEST(BmpDecoder, Rle8) {
  // Encoded run, absolute run with padding, end of line, end of bitmap
  const Bmp bmp = rle8(3, 2, {3, 1, 0, 0, 0, 3, 0, 1, 2, 0, 0, 1});
  expectPixels({kRed, kGreen, kBlue, kGreen, kGreen, kGreen}, bmp.decode());
}

TEST(BmpDecoder, Rle8AbsoluteWithoutPadding) {
  expectPixels({kRed, kGreen, kBlue, kRed},
               rle8(4, 1, {0, 4, 0, 1, 2, 0, 0, 1}).decode());
}

TEST(BmpDecoder, Rle4) {
  // Encoded run of two colors, absolute run with an odd number of pixels
  const Bmp bmp = rle4(5, 2, {5, 0x12, 0, 0, 0, 5, 0x01, 0x20, 0x10, 0, 0, 1});
  expectPixels({kRed, kGreen, kBlue, kRed, kGreen, //
                kGreen, kBlue, kGreen, kBlue, kGreen},
               bmp.decode());
}

TEST(BmpDecoder, RleTopDown) {
  expectPixels({kGreen, kBlue}, rle8(1, -2, {1, 1, 0, 0, 1, 2, 0, 1}).decode());
}

TEST(BmpDecoder, RleSkippedPixelsHaveFirstColor) {
  // Delta moves one pixel right and one row up
  expectPixels({kRed, kBlue, kGreen, kRed},
               rle8(2, 2, {1, 1, 0, 2, 0, 1, 1, 2, 0, 1}).decode());
  // The bitmap ends before the first pixel
  expectPixels({kRed, kRed}, rle8(2, 1, {0, 1}).decode());
}

TEST(BmpDecoder, RleDataAfterLastRowIsIgnored) {
  expectPixels({kGreen}, rle8(1, 1, {1, 1, 0, 0, 1, 2, 1, 2}).decode());
  // Delta to the end of the image
  expectPixels({kGreen}, rle8(1, 1, {1, 1, 0, 2, 0, 1, 1, 2}).decode());
}

TEST(BmpDecoder, RleWithoutEndOfBitmap) {
  expectPixels({kGreen, kGreen}, rle8(1, 2, {1, 1, 0, 0, 1, 1}).decode());

  // The image is not complete
  expectError(DecodeError::Truncated, rle8(2, 1, {1, 1}).decode());
  expectError(DecodeError::Truncated, rle8(1, 2, {1, 1}).decode());
  expectError(DecodeError::Truncated, rle8(1, 1, {}).decode());
}

TEST(BmpDecoder, RleTruncatedCommands) {
  expectError(DecodeError::Truncated, rle8(4, 1, {4}).decode());
  expectError(DecodeError::Truncated, rle8(4, 1, {0, 2, 1}).decode());
  expectError(DecodeError::Truncated, rle8(4, 1, {0, 4, 0, 1, 2}).decode());
  expectError(DecodeError::Truncated, rle4(4, 1, {0, 4, 0}).decode());
}

TEST(BmpDecoder, RleOutsideOfImage) {
  expectError(DecodeError::BadRleData, rle8(2, 1, {3, 1, 0, 1}).decode());
  expectError(DecodeError::BadRleData, rle8(2, 1, {1, 1, 2, 1}).decode());
  expectError(DecodeError::BadRleData,
              rle8(2, 1, {0, 3, 1, 1, 1, 0, 0, 1}).decode());
  expectError(DecodeError::BadRleData, rle8(2, 1, {0, 2, 3, 0}).decode());
  expectError(DecodeError::BadRleData, rle8(2, 1, {0, 2, 0, 2}).decode());
}

// Any part of a valid file must be rejected without reading outside of it.
// Sanitizers check the second part of this statement.
TEST(BmpDecoder, EveryTruncatedFileIsRejected) {
  std::vector<Bmp> images(4);

  images[0].width = 3;
  images[0].height = 2;
  images[0].pixels.resize(24);

  images[1].bitCount = 32;
  images[1].compression = 6;
  images[1].masks = masks({0xFF, 0xFF00, 0xFF0000, 0xFF000000});
  images[1].pixels.resize(4);

  images[2] = rle8(4, 2, {4, 1, 0, 0, 0, 3, 0, 1, 2, 0, 0, 1});
  images[3] = rle4(4, 2, {4, 1, 0, 0, 0, 3, 0, 1, 0, 1});

  for (const Bmp &image : images) {
    const Bytes file = image.build();
    EXPECT_TRUE(BmpDecoder(file.data(), file.size()).isValid());
    for (size_t size = 0; size < file.size(); ++size) {
      const Bytes part(file.begin(),
                       file.begin() + static_cast<std::ptrdiff_t>(size));
      EXPECT_FALSE(BmpDecoder(part.data(), part.size()).isValid())
          << size << " bytes of " << file.size();
    }
  }
}
