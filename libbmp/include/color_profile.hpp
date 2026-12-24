#ifndef LIBBMP_INCLUDE_COLOR_PROFILE_HPP_
#define LIBBMP_INCLUDE_COLOR_PROFILE_HPP_

#include <cstdint>
#include <string>
#include <vector>

namespace Decoder {

// Color space of the image from V4 and V5 headers. The library does not convert
// pixels, pass the profile to a color management system for that.
struct ColorProfile {
  enum class Type {
    None,       // the header is older than V4 or the value is unknown
    Srgb,       // sRGB
    Windows,    // default color space of Windows, it is sRGB too
    Calibrated, // endpoints and gamma are in the header
    Embedded,   // ICC profile is in the file, see "icc"
    Linked,     // ICC profile is in another file, see "fileName"
    Broken      // ICC profile or the name of its file is outside of the file
  };

  // What to do with colors that the output device does not have
  enum class Intent {
    None = 0,
    Saturation = 1,           // LCS_GM_BUSINESS
    RelativeColorimetric = 2, // LCS_GM_GRAPHICS
    Perceptual = 4,           // LCS_GM_IMAGES
    AbsoluteColorimetric = 8  // LCS_GM_ABS_COLORIMETRIC
  };

  // CIE XYZ color
  struct Endpoint {
    double x{0};
    double y{0};
    double z{0};
  };

  Type type{Type::None};
  Intent intent{Intent::None}; // only in V5 headers

  // Only for Type::Calibrated
  Endpoint red{};
  Endpoint green{};
  Endpoint blue{};
  double gammaRed{0};
  double gammaGreen{0};
  double gammaBlue{0};

  std::vector<uint8_t> icc{}; // only for Type::Embedded
  std::string fileName{};     // only for Type::Linked, in Windows-1252 encoding
};

} // namespace Decoder

#endif // LIBBMP_INCLUDE_COLOR_PROFILE_HPP_
