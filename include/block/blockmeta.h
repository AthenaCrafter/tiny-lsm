#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tiny_lsm {

class BlockMeta {
  friend class BlockMetaTest;

 public:
  size_t offset_;
  std::string first_key_;
  std::string last_key_;

 public:
  BlockMeta();
  BlockMeta(size_t offset, const std::string &first_key, const std::string &last_key);

  static void encode_meta_to_slice(std::vector<BlockMeta> &meta_entries,
                                   std::vector<uint8_t> &metadata);
  static std::vector<BlockMeta> decode_meta_from_slice(const std::vector<uint8_t> &metadata);
};
}  // namespace tiny_lsm
