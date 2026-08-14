#pragma once

#include <algorithm>
#include <cstddef>
#include <numeric>

namespace leisure::render_detail {

inline size_t StorageBufferElementAlignment(
    size_t element_size, size_t descriptor_offset_alignment) {
  if (element_size == 0) {
    return 1;
  }
  descriptor_offset_alignment =
      std::max<size_t>(1, descriptor_offset_alignment);
  return descriptor_offset_alignment /
         std::gcd(element_size, descriptor_offset_alignment);
}

inline size_t AlignStorageBufferElementIndex(
    size_t element_index, size_t element_size,
    size_t descriptor_offset_alignment) {
  const size_t element_alignment = StorageBufferElementAlignment(
      element_size, descriptor_offset_alignment);
  const size_t remainder = element_index % element_alignment;
  return remainder == 0
             ? element_index
             : element_index + element_alignment - remainder;
}

} // namespace leisure::render_detail
