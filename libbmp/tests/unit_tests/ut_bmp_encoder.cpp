#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "bmp_decoder.hpp"
#include "bmp_encoder.hpp"

using Decoder::BmpDecoder;
using Decoder::ColorProfile;
using Encoder::BmpEncoder;
using Encoder::EncodeError;
using Encoder::EncodeOptions;
using Bytes = std::vector<uint8_t>;
using Color = BmpDecoder::PixelColor;

namespace {

Bytes encode(const BmpEncoder &aEncoder) {
  Bytes file;
  EXPECT_STREQ("no error", toString(aEncoder.encode(file)));
  return file;
}

BmpDecoder decode(const Bytes &aFile) {
  return BmpDecoder(aFile.data(), aFile.size());
}

uint32_t u32(const Bytes &aFile, size_t aOffset) {
  return aFile[aOffset] | static_cast<uint32_t>(aFile[aOffset + 1]) << 8 |
         static_cast<uint32_t>(aFile[aOffset + 2]) << 16 |
         static_cast<uint32_t>(aFile[aOffset + 3]) << 24;
}

// Runs, pairs and noise of different length, the same on every platform
Color testPixel(uint32_t aX, uint32_t aY, uint32_t aColors) {
  uint32_t number = 0;
  switch (aY % 4) {
  case 0: // noise
    number = (aX * 7919 + aY * 104729) >> 3;
    break;
  case 1: // runs
    number = aX / (aY + 1);
    break;
  case 2: // one run
    number = aY;
    break;
  default: // pairs, then noise
    number = aX % 40 < 20 ? aX % 2 : aX * 31 >> 2;
    break;
  }
  number %= aColors;
  return Color{static_cast<uint8_t>(number * 37),
               static_cast<uint8_t>(255 - number),
               static_cast<uint8_t>(number * 11), 0};
}

struct Mode {
  uint16_t bitCount;
  bool hasAlpha;
  bool isRle;
  bool isTopDown;
};

class EncoderModes : public ::testing::TestWithParam<Mode> {};

} // namespace

// All combinations that the format has. The decoder is checked by files of
// other programs, so it can check the encoder.
TEST_P(EncoderModes, DecodedImageIsTheSame) {
  const Mode mode = GetParam();
  const uint32_t colors = mode.bitCount < 8 ? 1u << mode.bitCount : 256;

  // All paddings of rows, and rows longer than the longest run
  for (uint32_t width : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 33u, 600u}) {
    BmpEncoder encoder(width, 9);
    encoder.options().bitCount = mode.bitCount;
    encoder.options().hasAlpha = mode.hasAlpha;
    encoder.options().isRle = mode.isRle;
    encoder.options().isTopDown = mode.isTopDown;
    for (uint32_t y = 0; y < 9; ++y) {
      for (uint32_t x = 0; x < width; ++x) {
        Color color = testPixel(x, y, colors);
        color.Alpha = static_cast<uint8_t>(x * y);
        ASSERT_TRUE(encoder.setPixelColor(x, y, color));
      }
    }

    const Bytes file = encode(encoder);
    const BmpDecoder decoder = decode(file);
    ASSERT_STREQ("no error", toString(decoder.error())) << width;
    EXPECT_EQ(file.size(), decoder.fileSizeFromHeader());
    EXPECT_EQ(mode.bitCount, decoder.bitCount());
    EXPECT_EQ(mode.hasAlpha, decoder.hasAlpha());
    ASSERT_EQ(width, decoder.width());
    ASSERT_EQ(9u, decoder.height());

    // Channels of 16 bit images have 4 - 6 bits
    const int tolerance = mode.bitCount != 16 ? 0 : (mode.hasAlpha ? 9 : 5);
    for (uint32_t y = 0; y < 9; ++y) {
      for (uint32_t x = 0; x < width; ++x) {
        const Color expected = testPixel(x, y, colors);
        Color actual;
        decoder.pixelColor(x, y, actual);
        ASSERT_NEAR(expected.Red, actual.Red, tolerance) << x << ", " << y;
        ASSERT_NEAR(expected.Green, actual.Green, tolerance) << x << ", " << y;
        ASSERT_NEAR(expected.Blue, actual.Blue, tolerance) << x << ", " << y;
        ASSERT_NEAR(mode.hasAlpha ? static_cast<uint8_t>(x * y) : 0,
                    actual.Alpha, tolerance)
            << x << ", " << y;
      }
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    All, EncoderModes,
    ::testing::Values(
        Mode{1, false, false, false}, Mode{1, false, false, true},
        Mode{2, false, false, false}, Mode{2, false, false, true},
        Mode{4, false, false, false}, Mode{4, false, false, true},
        Mode{4, false, true, false}, Mode{8, false, false, false},
        Mode{8, false, false, true}, Mode{8, false, true, false},
        Mode{16, false, false, false}, Mode{16, false, false, true},
        Mode{16, true, false, false}, Mode{16, true, false, true},
        Mode{24, false, false, false}, Mode{24, false, false, true},
        Mode{32, false, false, false}, Mode{32, false, false, true},
        Mode{32, true, false, false}, Mode{32, true, false, true}),
    [](const auto &aInfo) {
      return std::to_string(aInfo.param.bitCount) + "bit" +
             (aInfo.param.hasAlpha ? "_alpha" : "") +
             (aInfo.param.isRle ? "_rle" : "") +
             (aInfo.param.isTopDown ? "_topdown" : "");
    });

TEST(BmpEncoder, WholeFile) {
  BmpEncoder encoder(2, 1);
  encoder.setPixelColor(0, 0, Color{1, 2, 3});
  encoder.setPixelColor(1, 0, Color{4, 5, 6});
  encoder.options().horizontalResolution = 2835;
  encoder.options().verticalResolution = -1;

  const Bytes expected{
      'B',  'M',  62, 0, 0,    0,    0,    0,    0, 0, 54, 0,
      0,    0,                                                // file header
      40,   0,    0,  0, 2,    0,    0,    0,    1, 0, 0,  0, // size
      1,    0,    24, 0, 0,    0,    0,    0,    8, 0, 0,  0, // format
      0x13, 0x0B, 0,  0, 0xFF, 0xFF, 0xFF, 0xFF,              // resolution
      0,    0,    0,  0, 0,    0,    0,    0,                 // colors
      3,    2,    1,  6, 5,    4,    0,    0};                // B, G, R
  EXPECT_EQ(expected, encode(encoder));
}

TEST(BmpEncoder, RleIsSmall) {
  BmpEncoder encoder(600, 100);
  encoder.options().bitCount = 8;
  encoder.options().isRle = true;
  // Header, palette of one color, three runs and the end for every row
  EXPECT_EQ(54u + 4u + 100u * 8u, encode(encoder).size());
}

TEST(BmpEncoder, RleCommands) {
  // One color twice, three different ones, five equal ones
  const uint8_t values[] = {0, 0, 1, 2, 3, 4, 4, 4, 4, 4};
  BmpEncoder encoder(10, 1);
  for (uint32_t x = 0; x < 10; ++x)
    encoder.setPixelColor(x, 0, Color{values[x], 0, 0});
  encoder.options().isRle = true;

  encoder.options().bitCount = 8;
  Bytes file = encode(encoder);
  EXPECT_EQ(Bytes({0, 5, 0, 0, 1, 2, 3, 0, 5, 4, 0, 1}),
            Bytes(file.begin() + 54 + 5 * 4, file.end()));

  encoder.options().bitCount = 4;
  file = encode(encoder);
  EXPECT_EQ(Bytes({0, 5, 0x00, 0x12, 0x30, 0, 5, 0x44, 0, 1}),
            Bytes(file.begin() + 54 + 5 * 4, file.end()));
}

TEST(BmpEncoder, SizeAndPixels) {
  BmpEncoder encoder(3, 2);
  EXPECT_EQ(3u, encoder.width());
  EXPECT_EQ(2u, encoder.height());
  EXPECT_TRUE(encoder.setPixelColor(2, 1, Color{1, 2, 3}));
  EXPECT_FALSE(encoder.setPixelColor(3, 1, Color{1, 2, 3}));
  EXPECT_FALSE(encoder.setPixelColor(2, 2, Color{1, 2, 3}));

  const BmpDecoder decoder = decode(encode(encoder));
  Color color{9, 9, 9};
  decoder.pixelColor(0, 0, color);
  EXPECT_TRUE(Color(0, 0, 0) == color);
}

TEST(BmpEncoder, CopyOfDecodedImage) {
  BmpEncoder source(2, 1);
  source.setPixelColor(1, 0, Color{1, 2, 3, 4});
  source.options().horizontalResolution = 100;
  source.options().verticalResolution = 200;
  source.options().colorProfile.type = ColorProfile::Type::Windows;

  // Without alpha channel
  const BmpEncoder copy(decode(encode(source)));
  EXPECT_EQ(24u, copy.options().bitCount);
  EXPECT_FALSE(copy.options().hasAlpha);
  EXPECT_EQ(100, copy.options().horizontalResolution);
  EXPECT_EQ(200, copy.options().verticalResolution);
  EXPECT_EQ(encode(source), encode(copy));

  // With alpha channel
  source.options().bitCount = 32;
  source.options().hasAlpha = true;
  const BmpEncoder alphaCopy(decode(encode(source)));
  EXPECT_EQ(32u, alphaCopy.options().bitCount);
  EXPECT_TRUE(alphaCopy.options().hasAlpha);
  EXPECT_EQ(encode(source), encode(alphaCopy));

  // Invalid image
  Bytes file;
  EXPECT_EQ(EncodeError::BadDimensions,
            BmpEncoder(BmpDecoder(nullptr, 0)).encode(file));
}

// Color profile

TEST(BmpEncoder, ColorProfiles) {
  BmpEncoder encoder(3, 1);
  encoder.options().bitCount = 8; // the profile is after palette and pixels
  ColorProfile &profile = encoder.options().colorProfile;
  profile.intent = ColorProfile::Intent::Saturation;

  profile.type = ColorProfile::Type::Embedded;
  profile.icc = {1, 2, 3, 4, 5};
  Bytes file = encode(encoder);
  EXPECT_EQ(124u, u32(file, 14));
  EXPECT_EQ(file.size(), u32(file, 2));
  BmpDecoder decoder = decode(file);
  EXPECT_EQ(ColorProfile::Type::Embedded, decoder.colorProfile().type);
  EXPECT_EQ(ColorProfile::Intent::Saturation, decoder.colorProfile().intent);
  EXPECT_EQ(profile.icc, decoder.colorProfile().icc);

  profile.type = ColorProfile::Type::Linked;
  profile.fileName = "C:\\profile.icc";
  decoder = decode(encode(encoder));
  EXPECT_EQ(ColorProfile::Type::Linked, decoder.colorProfile().type);
  EXPECT_EQ(profile.fileName, decoder.colorProfile().fileName);

  for (auto type : {ColorProfile::Type::Srgb, ColorProfile::Type::Windows}) {
    profile.type = type;
    EXPECT_EQ(type, decode(encode(encoder)).colorProfile().type);
  }

  // These two do not need V5 header
  for (auto type : {ColorProfile::Type::None, ColorProfile::Type::Broken}) {
    profile.type = type;
    EXPECT_EQ(40u, u32(encode(encoder), 14));
  }
}

TEST(BmpEncoder, CalibratedColorProfile) {
  BmpEncoder encoder(1, 1);
  ColorProfile &profile = encoder.options().colorProfile;
  profile.type = ColorProfile::Type::Calibrated;
  profile.red = {0.64, 0.33, -0.03};
  profile.green = {100, -100, std::numeric_limits<double>::quiet_NaN()};
  profile.gammaRed = 2.2;
  profile.gammaGreen = -1;
  profile.gammaBlue = 1e9;

  const BmpDecoder decoder = decode(encode(encoder));
  const ColorProfile &actual = decoder.colorProfile();
  EXPECT_EQ(ColorProfile::Type::Calibrated, actual.type);
  EXPECT_NEAR(0.64, actual.red.x, 1e-9);
  EXPECT_NEAR(0.33, actual.red.y, 1e-9);
  EXPECT_NEAR(-0.03, actual.red.z, 1e-9);
  EXPECT_NEAR(2.0, actual.green.x, 1e-8); // clipped
  EXPECT_DOUBLE_EQ(-2.0, actual.green.y);
  EXPECT_DOUBLE_EQ(-2.0, actual.green.z);
  EXPECT_DOUBLE_EQ(0, actual.blue.x);
  EXPECT_NEAR(2.2, actual.gammaRed, 1e-5);
  EXPECT_DOUBLE_EQ(0, actual.gammaGreen);
  EXPECT_DOUBLE_EQ(65535, actual.gammaBlue);
}

// Errors

TEST(EncodeError, EveryErrorHasItsOwnText) {
  const int last = static_cast<int>(EncodeError::CannotWriteFile);
  std::set<std::string> texts;
  for (int i = 0; i <= last + 1; ++i)
    texts.insert(toString(static_cast<EncodeError>(i)));
  EXPECT_EQ(static_cast<size_t>(last) + 2, texts.size());
  EXPECT_EQ(1u, texts.count("unknown error"));
}

TEST(BmpEncoder, BadDimensions) {
  const uint32_t max = std::numeric_limits<uint32_t>::max();
  const uint32_t sizes[][2] = {{0, 0},   {0, 1},     {1, 0},
                               {max, 0}, {max, max}, {16384, 16385}};
  for (const auto &size : sizes) {
    const BmpEncoder encoder(size[0], size[1]);
    Bytes file{1, 2, 3};
    EXPECT_EQ(EncodeError::BadDimensions, encoder.encode(file));
    EXPECT_EQ(Bytes({1, 2, 3}), file);
  }
}

TEST(BmpEncoder, BadOptions) {
  const Mode modes[] = {{0, false, false, false},  {3, false, false, false},
                        {64, false, false, false}, {8, true, false, false},
                        {24, true, false, false},  {1, false, true, false},
                        {2, false, true, false},   {16, false, true, false},
                        {24, false, true, false},  {32, false, true, false},
                        {4, false, true, true},    {8, false, true, true}};
  for (const Mode &mode : modes) {
    BmpEncoder encoder(1, 1);
    encoder.options().bitCount = mode.bitCount;
    encoder.options().hasAlpha = mode.hasAlpha;
    encoder.options().isRle = mode.isRle;
    encoder.options().isTopDown = mode.isTopDown;
    Bytes file;
    EXPECT_EQ(EncodeError::BadOptions, encoder.encode(file)) << mode.bitCount;
  }
}

TEST(BmpEncoder, BadColorProfile) {
  const size_t tooLarge = (size_t{1} << 26) + 1;
  Bytes file;
  BmpEncoder encoder(1, 1);
  ColorProfile &profile = encoder.options().colorProfile;

  profile.type = ColorProfile::Type::Embedded;
  EXPECT_EQ(EncodeError::BadOptions, encoder.encode(file));
  profile.icc.resize(tooLarge);
  EXPECT_EQ(EncodeError::BadOptions, encoder.encode(file));

  profile.type = ColorProfile::Type::Linked;
  EXPECT_EQ(EncodeError::BadOptions, encoder.encode(file));
  profile.fileName.resize(tooLarge, 'a');
  EXPECT_EQ(EncodeError::BadOptions, encoder.encode(file));
}

TEST(BmpEncoder, TooManyColors) {
  for (uint16_t bitCount = 1; bitCount <= 8;
       bitCount = static_cast<uint16_t>(bitCount * 2)) {
    const uint32_t colors = 1u << bitCount;
    BmpEncoder encoder(colors + 1, 1);
    encoder.options().bitCount = bitCount;
    for (uint32_t x = 0; x < colors; ++x)
      encoder.setPixelColor(x, 0, Color{static_cast<uint8_t>(x), 0, 0});
    Bytes file;
    EXPECT_EQ(EncodeError::None, encoder.encode(file));

    encoder.setPixelColor(colors, 0, Color{0, 1, 0});
    EXPECT_EQ(EncodeError::TooManyColors, encoder.encode(file));
  }
}

TEST(BmpEncoder, Save) {
  const std::string name = ::testing::TempDir() + "libbmp_encoder_save.bmp";
  BmpEncoder encoder(5, 4);
  encoder.setPixelColor(4, 3, Color{1, 2, 3});
  ASSERT_EQ(EncodeError::None, encoder.save(name));

  const BmpDecoder decoder(name);
  Color color;
  EXPECT_TRUE(decoder.pixelColor(4, 3, color));
  EXPECT_TRUE(Color(1, 2, 3) == color);
  EXPECT_EQ(0, std::remove(name.c_str()));

  EXPECT_EQ(EncodeError::CannotWriteFile, encoder.save("no/such/dir/a.bmp"));
  encoder.options().bitCount = 5;
  EXPECT_EQ(EncodeError::BadOptions, encoder.save(name));
}
