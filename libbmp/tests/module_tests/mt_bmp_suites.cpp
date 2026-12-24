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
  const Decoder::BmpDecoder bmp(LIBBMP_THIRDPARTY_DIR "/" + GetParam().name);
  EXPECT_EQ(GetParam().expected, describe(bmp));
}

INSTANTIATE_TEST_SUITE_P(All, BmpSuites, ::testing::ValuesIn(readSuites()),
                         testName);

TEST(BmpSuitesList, IsNotEmpty) { EXPECT_EQ(224u, readSuites().size()); }
