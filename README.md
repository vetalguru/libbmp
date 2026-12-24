# libbmp

[![CI](https://github.com/vetalguru/libbmp/actions/workflows/ci-build.yml/badge.svg?branch=main)](https://github.com/vetalguru/libbmp/actions/workflows/ci-build.yml)

C++14 library to read and write the BMP file format. It uses libpng and
libjpeg-turbo to read PNG and JPEG images embedded in BMP files. Both are
optional, there are no other dependencies.

## Usage

```cpp
#include <iostream>

#include "bmp_decoder.hpp"

int main() {
  const Decoder::BmpDecoder bmp("image.bmp");
  if (!bmp.isValid()) {
    std::cerr << toString(bmp.error()) << '\n';
    return 1;
  }

  // (0, 0) is the top left corner
  Decoder::BmpDecoder::PixelColor color;
  bmp.pixelColor(bmp.width() - 1, 0, color);
  std::cout << int{color.Red} << ' ' << int{color.Green} << ' '
            << int{color.Blue} << '\n';
}
```

`BmpDecoder(data, size)` decodes an image from memory.

`Alpha` is meaningful only if `hasAlpha()` returns true. It is 0 for all pixels
of an image without an alpha channel.

`colorProfile()` returns the color space from the header: sRGB, endpoints and
gamma, an embedded ICC profile or the name of a file with it. The library does
not convert colors, use a color management system, like Little CMS, for that.

### Writing

```cpp
#include "bmp_encoder.hpp"

Encoder::BmpEncoder bmp(640, 480);
bmp.setPixelColor(0, 0, {255, 0, 0});
bmp.options().bitCount = 8;
bmp.options().isRle = true;
if (bmp.save("image.bmp") != Encoder::EncodeError::None)
  return 1;
```

`BmpEncoder(decoder)` copies a decoded image with its resolution and color
profile. `encode()` writes the file to memory.

The encoder writes 1, 2, 4, 8, 16, 24 and 32 bits per pixel, RLE4 and RLE8,
an alpha channel (16 and 32 bits), color profiles, bottom-up and top-down rows.
Images with up to 8 bits need a palette, so the number of colors is limited:
reduce it before, the encoder does not change colors. Old and rare formats are
only read: OS/2, 64 bits per pixel, embedded PNG and JPEG.

## Formats that can be read

| | |
|---|---|
| Bits per pixel | 1, 2, 4, 8, 16, 24, 32, 64 |
| Compression | none, RLE4, RLE8, RLE24, Huffman 1D, color masks (`BI_BITFIELDS`, `BI_ALPHABITFIELDS`) |
| Headers | OS/2 1.x and 2.x, `BITMAPINFOHEADER`, V2, V3, V4, V5 |
| Embedded images | PNG and JPEG (`BI_PNG`, `BI_JPEG`) |
| Row order | bottom-up and top-down |
| Color profiles | sRGB, calibrated RGB, embedded and linked ICC |
| Containers | single image, OS/2 bitmap array (`BA`) |

An OS/2 bitmap array can have several images: `imageCount()` returns their
number, `BmpDecoder(fileName, index)` decodes one of them.

Not supported, because they are not images in BMP files: OS/2 icons and pointers
(`IC`, `PT`, `CI`, `CP`), and CMYK bitmaps, which exist only inside of WMF files.

How unusual files are handled:

- A truncated file or a file with a broken header is rejected, `error()` tells
  the reason.
- Fields that do not affect the pixels (size of the file, number of planes,
  resolution, color profile) are not checked.
- A pixel with an index outside of the palette is black.
- Pixels skipped in RLE data get the first color of the palette, in RLE24 they
  are black.
- Channels are returned with 8 bits. Images with 64 bits per pixel are linear,
  they are converted to sRGB.
- A compressed image can have up to 67 108 864 pixels (8192 x 8192), because a
  file of several bytes can declare an image of any size.

## Build

CMake 3.16 or newer is required. The tests use googletest from a submodule.

Install libpng and libjpeg-turbo first, or turn them off with the options below:

```sh
sudo apt install libpng-dev libturbojpeg0-dev      # Debian and Ubuntu
brew install libpng jpeg-turbo                     # macOS
vcpkg install libpng "libjpeg-turbo[turbojpeg]"    # Windows
```

```sh
git clone --recurse-submodules https://github.com/vetalguru/libbmp.git
cd libbmp
cmake -S . -B BUILD -DCMAKE_BUILD_TYPE=Release
cmake --build BUILD
ctest --test-dir BUILD
```

`sample` prints information about an image and can convert it to PPM:

```sh
BUILD/sample/sample image.bmp image.ppm
```

| Option | Default | |
|---|---|---|
| `LIBBMP_WITH_PNG` | `ON` | read embedded PNG images, needs libpng 1.6 |
| `LIBBMP_WITH_JPEG` | `ON` | read embedded JPEG images, needs libjpeg-turbo |
| `LIBBMP_BUILD_TESTS` | `ON`, `OFF` in a subdirectory | build tests |
| `LIBBMP_BUILD_SAMPLE` | `ON`, `OFF` in a subdirectory | build the sample |
| `LIBBMP_WARNINGS_AS_ERRORS` | `OFF` | treat warnings as errors |

## Use in a CMake project

Add the repository with `add_subdirectory()`, or install the library with
`cmake --install BUILD` and find it:

```cmake
find_package(libbmp 0.1 REQUIRED)
target_link_libraries(app PRIVATE libbmp::bmp)
```

## Tests

The tests decode all files of [BMP Suite](thirdparty/bmpsuite-2.8) and
[Bitmap Test Suite](thirdparty/bmptestsuite-0.9), both sets of images are in the
public domain. CI runs them on Linux, macOS and Windows, with sanitizers and on
a big-endian machine (s390x in QEMU), and requires 100% coverage of lines and
branches.

## License

[MIT](LICENSE). It does not cover the files of other authors:

- `thirdparty/bmpsuite-2.8` and `thirdparty/bmptestsuite-0.9`: public domain, except for
  the ICC profiles embedded in some of the images
- `thirdparty/googletest`: BSD 3-Clause, used only by the tests
- libpng and libjpeg-turbo are not a part of the repository. Their licenses allow
  any use, but ask to mention them in the documentation of a program
- `docs/BMPfileFormat.png`: the diagram from Wikipedia, under its own license
