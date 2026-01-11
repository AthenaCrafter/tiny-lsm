#include "../../include/block/blockmeta.h"

#include <cstring>
#include <functional>
#include <stdexcept>

#include "../../include/utils/hash.h"

namespace tiny_lsm {

BlockMeta::BlockMeta() : offset_(0), first_key_(""), last_key_("") {}
BlockMeta::BlockMeta(size_t offset, const std::string &first_key, const std::string &last_key)
    : offset_(offset), first_key_(first_key), last_key_(last_key) {}

void BlockMeta::encode_meta_to_slice(std::vector<BlockMeta> &meta_entries,
                                     std::vector<uint8_t> &metadata) {
  void *dst;
  size_t pre_len;

  // blockmeta entry num
  metadata.resize(sizeof(uint32_t));
  dst = metadata.data();
  uint32_t entry_nums = meta_entries.size();
  memcpy(dst, &entry_nums, sizeof(uint32_t));

  // block entry
  uint16_t first_key_len, last_key_len, entry_len;
  for (BlockMeta &blockmeta : meta_entries) {
    first_key_len = blockmeta.first_key_.length();
    last_key_len = blockmeta.last_key_.length();
    entry_len =
        sizeof(uint32_t) + sizeof(uint16_t) + first_key_len + sizeof(uint16_t) + last_key_len;

    // change dst
    pre_len = metadata.size();
    metadata.resize(metadata.size() + entry_len);
    dst = metadata.data() + pre_len;

    memcpy(dst, &blockmeta.offset_, sizeof(uint32_t));  // offset
    dst += sizeof(uint32_t);

    memcpy(dst, &first_key_len, sizeof(uint16_t));  // first key
    dst += sizeof(uint16_t);
    memcpy(dst, blockmeta.first_key_.data(), first_key_len);
    dst += first_key_len;

    memcpy(dst, &last_key_len, sizeof(uint16_t));  // last key
    dst += sizeof(uint16_t);
    memcpy(dst, blockmeta.last_key_.data(), last_key_len);
  }

  // hash
  uint32_t hash =
      calculate_hash(metadata.data() + sizeof(uint32_t), metadata.size() - sizeof(uint32_t));
  pre_len = metadata.size();
  metadata.resize(metadata.size() + sizeof(uint32_t));
  dst = metadata.data() + pre_len;
  memcpy(dst, &hash, sizeof(uint32_t));
}

std::vector<BlockMeta> BlockMeta::decode_meta_from_slice(const std::vector<uint8_t> &metadata) {
  void *src = (void *)metadata.data();
  size_t remaining_size = metadata.size();
  uint8_t *hash_start;
  size_t hash_size;
  uint32_t target_hash, cur_hash;

  // blockmeta entry num
  uint32_t num_entries;
  if (remaining_size < sizeof(uint32_t)) {
    throw std::runtime_error("metadata not enough");
  }
  memcpy(&num_entries, src, sizeof(uint32_t));
  src = (void *)metadata.data();
  src += sizeof(uint32_t);
  remaining_size -= sizeof(uint32_t);
  hash_start = (uint8_t *)src;

  std::vector<BlockMeta> res;
  res.resize(num_entries);

  // blockmeta entry
  uint32_t offset;
  uint16_t first_key_len, last_key_len;
  std::string first_key, last_key;
  for (size_t i = 0; i < num_entries; ++i) {
    // offset
    if (remaining_size < sizeof(uint32_t)) {
      throw std::runtime_error("metadata not enough");
    }
    memcpy(&offset, src, sizeof(uint32_t));
    src += sizeof(uint32_t);
    remaining_size -= sizeof(uint32_t);

    // first_key_len
    if (remaining_size < sizeof(uint16_t)) {
      throw std::runtime_error("metadata not enough");
    }
    memcpy(&first_key_len, src, sizeof(uint16_t));
    src += sizeof(uint16_t);
    remaining_size -= sizeof(uint16_t);

    // first_key
    if (remaining_size < first_key_len) {
      throw std::runtime_error("metadata not enough");
    }
    first_key = std::string(static_cast<const char *>(src), first_key_len);
    src += first_key_len;
    remaining_size -= first_key_len;

    // last_key_len
    if (remaining_size < sizeof(uint16_t)) {
      throw std::runtime_error("metadata not enough");
    }
    memcpy(&last_key_len, src, sizeof(uint16_t));
    src += sizeof(uint16_t);
    remaining_size -= sizeof(uint16_t);

    // last_key
    if (remaining_size < last_key_len) {
      throw std::runtime_error("metadata not enough");
    }
    last_key = std::string(static_cast<const char *>(src), last_key_len);
    src += last_key_len;
    remaining_size -= last_key_len;

    res[i] = BlockMeta(offset, first_key, last_key);
  }

  // hash validation
  hash_size = (uint8_t *)src - hash_start;
  cur_hash = calculate_hash(hash_start, hash_size);
  memcpy(&target_hash, src, sizeof(uint32_t));
  if (target_hash != cur_hash) {
    throw std::runtime_error("hash incorrect");
  }

  return std::move(res);
}
}  // namespace tiny_lsm