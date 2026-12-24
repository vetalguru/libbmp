#ifndef LIBBMP_SRC_BYTE_READER_HPP_
#define LIBBMP_SRC_BYTE_READER_HPP_

#include <cstddef>
#include <cstdint>

namespace Decoder {

// Little-endian access to the file, does not depend on the host byte order.
// Callers check the bounds with has().
class ByteReader {
public:
  ByteReader(const uint8_t *aData, size_t aSize)
      : m_data{aData}, m_size{aSize} {}

  size_t size() const { return m_size; }

  bool has(uint64_t aOffset, uint64_t aCount) const {
    return aOffset <= m_size && aCount <= m_size - aOffset;
  }

  uint8_t u8(uint64_t aOffset) const {
    return m_data[static_cast<size_t>(aOffset)];
  }

  uint16_t u16(uint64_t aOffset) const {
    return static_cast<uint16_t>(little(aOffset, 2));
  }

  uint32_t u32(uint64_t aOffset) const { return little(aOffset, 4); }

  uint32_t little(uint64_t aOffset, unsigned aBytes) const {
    uint32_t value = 0;
    for (unsigned i = 0; i < aBytes; ++i)
      value |= static_cast<uint32_t>(u8(aOffset + i)) << (8 * i);
    return value;
  }

private:
  const uint8_t *m_data;
  size_t m_size;
};

} // namespace Decoder

#endif // LIBBMP_SRC_BYTE_READER_HPP_
