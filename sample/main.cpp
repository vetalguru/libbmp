#include <fstream>
#include <iostream>
#include <string>

#include "bmp_decoder.hpp"

namespace {

bool saveAsPpm(const Decoder::BmpDecoder &aBmp, const std::string &aFileName) {
  std::ofstream stream(aFileName, std::ios::binary);
  stream << "P6\n" << aBmp.width() << ' ' << aBmp.height() << "\n255\n";
  for (uint32_t y = 0; y < aBmp.height(); ++y) {
    for (uint32_t x = 0; x < aBmp.width(); ++x) {
      Decoder::BmpDecoder::PixelColor color;
      aBmp.pixelColor(x, y, color);
      stream.put(static_cast<char>(color.Red))
          .put(static_cast<char>(color.Green))
          .put(static_cast<char>(color.Blue));
    }
  }
  stream.close();
  return stream.good();
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc != 2 && argc != 3) {
    std::cerr << "Usage: " << argv[0] << " <file.bmp> [output.ppm]\n";
    return 2;
  }

  const Decoder::BmpDecoder bmp{std::string{argv[1]}};
  if (!bmp.isValid()) {
    std::cerr << argv[1] << ": " << toString(bmp.error()) << '\n';
    return 1;
  }

  std::cout << argv[1] << ": " << bmp.width() << 'x' << bmp.height() << ", "
            << bmp.bitCount() << " bits per pixel"
            << (bmp.hasAlpha() ? ", with alpha" : "") << '\n';

  if (argc == 3 && !saveAsPpm(bmp, argv[2])) {
    std::cerr << argv[2] << ": cannot write the file\n";
    return 1;
  }

  return 0;
}
