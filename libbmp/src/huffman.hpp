#ifndef LIBBMP_SRC_HUFFMAN_HPP_
#define LIBBMP_SRC_HUFFMAN_HPP_

#include <array>
#include <cstddef>
#include <cstdint>

#include "byte_reader.hpp"

namespace Decoder {

// Decoder of Huffman 1D (ITU-T T.4, one-dimensional coding), which is used by
// OS/2 bitmaps. A row is a sequence of white and black runs of pixels.
class HuffmanReader {
public:
  enum class Status { Ok, EndOfData, BadCode };

  HuffmanReader(const ByteReader &aReader, uint64_t aOffset);

  // Skips "end of line" codes and fill bits before a row
  void skipEndOfLine();

  Status readRun(bool aIsBlack, uint32_t &aLength);

private:
  static const unsigned kMaxCodeLength = 13;

  struct Code {
    uint16_t run{0};
    uint8_t length{0}; // 0 if there is no such code
  };

  // Finds a code by the next kMaxCodeLength bits of the data
  class CodeTable {
  public:
    template <size_t ShortCount, size_t LongCount>
    CodeTable(const char *const (&aShortCodes)[ShortCount],
              const char *const (&aLongCodes)[LongCount]);

    const Code &find(uint32_t aBits) const { return m_codes[aBits]; }

  private:
    template <size_t Count>
    void add(const char *const (&aCodes)[Count], unsigned aRun, unsigned aStep);

  private:
    std::array<Code, 1u << kMaxCodeLength> m_codes;
  };

  // Next bits without moving, zeros after the end of the data
  uint32_t peek(unsigned aCount) const;

  uint64_t size() const { return uint64_t{m_reader.size()} * 8; }

private:
  const ByteReader &m_reader;
  uint64_t m_bit;
  const CodeTable m_white;
  const CodeTable m_black;
};

} // namespace Decoder

#endif // LIBBMP_SRC_HUFFMAN_HPP_
