#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "bmp_decoder.hpp"

// Files of PNG and JPEG images inside of BMP, 17 x 11 pixels. The images and
// the pixels that are expected from them ("_expected.bmp") were made by Pillow.

using Decoder::BmpDecoder;
using Decoder::DecodeError;
using Bytes = std::vector<uint8_t>;

namespace {

const std::string kDirectory = LIBBMP_TEST_DATA_DIR "/embedded/";

const size_t kWidthOffset = 18;
const size_t kHeightOffset = 22;
const size_t kPixelsOffset = 54;

Bytes readFile(const std::string &aName) {
  std::ifstream stream(kDirectory + aName + ".bmp", std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(stream), {});
}

DecodeError decode(const Bytes &aFile) {
  return BmpDecoder(aFile.data(), aFile.size()).error();
}

class EmbeddedImage : public ::testing::TestWithParam<const char *> {
protected:
  bool isPng() const { return std::string(GetParam()).find("png") == 0; }
  bool isEnabled() const {
    return isPng() ? LIBBMP_TEST_WITH_PNG : LIBBMP_TEST_WITH_JPEG;
  }
};

} // namespace

TEST_P(EmbeddedImage, Decode) {
  const BmpDecoder bmp(kDirectory + GetParam() + ".bmp");
  if (!isEnabled()) {
    EXPECT_EQ(DecodeError::UnsupportedCompression, bmp.error());
    return;
  }

  const BmpDecoder expected(kDirectory + GetParam() + "_expected.bmp");
  ASSERT_TRUE(expected.isValid());
  ASSERT_STREQ("no error", toString(bmp.error()));
  ASSERT_EQ(expected.width(), bmp.width());
  ASSERT_EQ(expected.height(), bmp.height());
  EXPECT_EQ(expected.hasAlpha(), bmp.hasAlpha());

  // The standard allows JPEG decoders to round differently
  const int tolerance = isPng() ? 0 : 2;
  for (uint32_t y = 0; y < bmp.height(); ++y) {
    for (uint32_t x = 0; x < bmp.width(); ++x) {
      BmpDecoder::PixelColor a;
      BmpDecoder::PixelColor b;
      bmp.pixelColor(x, y, a);
      expected.pixelColor(x, y, b);
      EXPECT_NEAR(a.Red, b.Red, tolerance) << x << ", " << y;
      EXPECT_NEAR(a.Green, b.Green, tolerance) << x << ", " << y;
      EXPECT_NEAR(a.Blue, b.Blue, tolerance) << x << ", " << y;
      EXPECT_EQ(a.Alpha, b.Alpha) << x << ", " << y;
    }
  }
}

TEST_P(EmbeddedImage, BrokenDataIsRejected) {
  const DecodeError expected = isEnabled()
                                   ? DecodeError::BadCompressedData
                                   : DecodeError::UnsupportedCompression;
  const Bytes good = readFile(GetParam());

  Bytes bad = good;
  ++bad[kWidthOffset]; // another size than the embedded image has
  EXPECT_EQ(expected, decode(bad));
  bad = good;
  ++bad[kHeightOffset];
  EXPECT_EQ(expected, decode(bad));

  bad = good;
  std::fill(bad.begin() + kPixelsOffset, bad.end(), uint8_t{0});
  EXPECT_EQ(expected, decode(bad));

  // Without the second half, only the signature, nothing
  bad = good;
  bad.resize(kPixelsOffset + (good.size() - kPixelsOffset) / 2);
  EXPECT_EQ(expected, decode(bad));
  bad.resize(kPixelsOffset + 4);
  EXPECT_EQ(expected, decode(bad));
  bad.resize(kPixelsOffset);
  EXPECT_EQ(expected, decode(bad));
}

TEST_P(EmbeddedImage, HugeSizeIsRejected) {
  Bytes bad = readFile(GetParam());
  bad[kWidthOffset + 2] = 1; // 65553 pixels
  bad[kHeightOffset + 2] = 1;
  EXPECT_EQ(DecodeError::TooLarge, decode(bad));
}

INSTANTIATE_TEST_SUITE_P(
    All, EmbeddedImage,
    ::testing::Values("png_rgba", "png_rgb", "png_palette_alpha", "png_gray",
                      "png_gray16", "jpeg_444", "jpeg_420", "jpeg_progressive",
                      "jpeg_gray", "jpeg_cmyk", "jpeg_ycck"),
    [](const auto &aInfo) { return std::string(aInfo.param); });
