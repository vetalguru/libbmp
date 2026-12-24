#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

#include "bmp_decoder.hpp"
#include "pixel_hash.hpp"

namespace {

struct SuiteFile {
  std::string name;
  std::string expected;
};

// googletest prints bytes of the structure without it
std::ostream &operator<<(std::ostream &aStream, const SuiteFile &aFile) {
  return aStream << aFile.name;
}

std::vector<SuiteFile> readSuites() {
  std::vector<SuiteFile> files;
  std::ifstream stream(LIBBMP_TEST_DATA_DIR "/suites.txt");
  std::string line;
  while (std::getline(stream, line)) {
    const size_t separator = line.find('|');
    if (line.front() != '#')
      files.push_back({line.substr(0, separator), line.substr(separator + 1)});
  }
  return files;
}

std::string describe(const Decoder::BmpDecoder &aBmp) {
  if (!aBmp.isValid())
    return toString(aBmp.error());

  std::ostringstream stream;
  stream << aBmp.width() << 'x' << aBmp.height() << 'x' << aBmp.bitCount()
         << (aBmp.hasAlpha() ? " alpha " : " ") << std::hex << std::setw(16)
         << std::setfill('0') << pixelHash(aBmp);
  return stream.str();
}

class BmpSuites : public ::testing::TestWithParam<SuiteFile> {};

std::string testName(const ::testing::TestParamInfo<SuiteFile> &aInfo) {
  std::string name = aInfo.param.name;
  std::replace_if(
      name.begin(), name.end(),
      [](unsigned char aChar) { return !std::isalnum(aChar); }, '_');
  return name;
}

} // namespace

TEST_P(BmpSuites, Decode) {
  const std::string &name = GetParam().name;
  const bool isDisabled =
      (!LIBBMP_TEST_WITH_PNG && name.find("png") != std::string::npos) ||
      (!LIBBMP_TEST_WITH_JPEG && name.find("jpeg") != std::string::npos);

  const Decoder::BmpDecoder bmp(LIBBMP_THIRDPARTY_DIR "/" + name);
  EXPECT_EQ(isDisabled ? "unsupported compression" : GetParam().expected,
            describe(bmp));
}

INSTANTIATE_TEST_SUITE_P(All, BmpSuites, ::testing::ValuesIn(readSuites()),
                         testName);

// The file was compressed by libtiff. Its rows have all runs of white and black
// pixels that have their own code: 0, 1, ... 63, 64, 128, ... 2560. A row is
// "run" white pixels, "run" black pixels and white pixels until the end.
TEST(Huffman, AllRuns) {
  const Decoder::BmpDecoder bmp(LIBBMP_TEST_DATA_DIR "/huffman_all_runs.bmp");
  ASSERT_TRUE(bmp.isValid());
  ASSERT_EQ(5184u, bmp.width());
  ASSERT_EQ(64u + 40u, bmp.height());

  for (uint32_t y = 0; y < bmp.height(); ++y) {
    const uint32_t run = y < 64 ? y : (y - 63) * 64;
    uint32_t errors = 0;
    for (uint32_t x = 0; x < bmp.width(); ++x) {
      Decoder::BmpDecoder::PixelColor color;
      bmp.pixelColor(x, y, color);
      const bool isBlack = x >= run && x < run * 2;
      errors += color.Red != (isBlack ? 0 : 255);
    }
    EXPECT_EQ(0u, errors) << "run " << run;
  }
}

TEST(ColorProfile, Embedded) {
  const Decoder::BmpDecoder bmp(LIBBMP_THIRDPARTY_DIR
                                "/bmpsuite-2.8/q/rgb24prof.bmp");
  const Decoder::ColorProfile &profile = bmp.colorProfile();
  ASSERT_EQ(Decoder::ColorProfile::Type::Embedded, profile.type);
  EXPECT_EQ(Decoder::ColorProfile::Intent::Perceptual, profile.intent);
  // An ICC profile has the signature at offset 36
  ASSERT_EQ(3048u, profile.icc.size());
  EXPECT_EQ("acsp",
            std::string(profile.icc.begin() + 36, profile.icc.begin() + 40));
}

TEST(BmpSuitesList, IsNotEmpty) { EXPECT_EQ(237u, readSuites().size()); }
