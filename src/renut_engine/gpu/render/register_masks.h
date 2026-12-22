#pragma once

#include <bit>
#include <cstdint>

namespace renut::gpu {

// The shader uses one bit per register, low bit first. Device pending words
// and the replay masks use one bit per group of four, high bit first.
constexpr uint64_t FloatGroups(const uint32_t (&used)[8]) {
  uint64_t groups = 0;
  for (uint32_t word = 0; word < 8; ++word) {
    for (uint32_t bits = used[word]; bits;) {
      const uint32_t group = std::countr_zero(bits) / 4;
      groups |= uint64_t(1) << (63 - word * 8 - group);
      bits &= ~(0xFu << (4 * group));
    }
  }
  return groups;
}

// Groups are ordered most-significant first. Even a shader without float
// reads needs a valid address for the root descriptor. Indexed reads mark
// all groups in the shader compiler.
constexpr uint32_t FloatUploadBytes(uint64_t groups) {
  const uint32_t bytes = (64u - std::countr_zero(groups)) * 64u;
  return bytes ? (bytes + 255u) & ~255u : 256u;
}

// Expand each nonzero nibble to mark the whole group that was uploaded.
constexpr uint32_t UploadedRegisters(uint32_t bits) {
  bits |= bits >> 1;
  bits |= bits >> 2;
  return (bits & 0x11111111u) * 15u;
}

} // namespace renut::gpu
