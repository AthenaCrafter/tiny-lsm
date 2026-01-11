#include "../../include/block/block.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#include "../../include/block/block_iterator.h"

namespace tiny_lsm {

Block::Block(size_t capacity) : capacity_(capacity) {}

void Block::clear() {
  data_.clear();
  offsets_.clear();
  last_entry_len_ = 0;
}
void Block::set_capacity(size_t capacity) { capacity_ = capacity; }

bool Block::add_entry(const std::string &key, const std::string &value, uint64_t tranc_id,
                      bool force_write) {
  size_t cur_size = data_.size() + offsets_.size() * 2;

  if (!force_write && cur_size >= capacity_) {
    return false;
  }

  uint16_t cur_offset = offsets_.size() == 0 ? 0 : offsets_[offsets_.size() - 1] + last_entry_len_;

  uint16_t key_len = key.length(), value_len = value.length();
  last_entry_len_ = basic_entry_len_ + key_len + value_len;

  // data
  data_.resize(cur_offset + last_entry_len_);
  void *dst = data_.data() + cur_offset;

  memcpy(dst, &key_len, sizeof(uint16_t));  // key_len
  dst += sizeof(uint16_t);

  memcpy(dst, key.data(), key.length());  // key
  dst += key.length();

  memcpy(dst, &value_len, sizeof(uint16_t));  // value_len
  dst += sizeof(uint16_t);

  memcpy(dst, value.data(), value.length());  // value
  dst += value.length();

  memcpy(dst, &tranc_id, sizeof(uint64_t));  // tranc_id

  // offset
  offsets_.push_back(cur_offset);

  return true;
}
std::vector<uint8_t> Block::encode() {
  // data
  std::vector<uint8_t> res(data_);
  res.resize(data_.size() + offsets_.size() * sizeof(uint16_t) + sizeof(uint16_t));

  // offsets
  void *dst = res.data() + data_.size();
  for (auto &offset : offsets_) {
    memcpy(dst, &offset, sizeof(uint16_t));
    dst += sizeof(uint16_t);
  }

  // entry_num
  uint16_t entry_num = offsets_.size();
  memcpy(dst, &entry_num, sizeof(uint16_t));
  return std::move(res);
}
std::shared_ptr<Block> Block::decode(const std::vector<uint8_t> &encoded, bool with_hash) {
  if (encoded.size() <= sizeof(uint16_t)) {
    throw std::runtime_error("encoded vector size not enough");
  }

  // block entry num
  size_t encoded_end = encoded.size(), entry_num_begin = encoded_end - sizeof(uint16_t),
         offset_begin;
  uint16_t entry_num;
  memcpy(&entry_num, encoded.data() + entry_num_begin, sizeof(uint16_t));

  // offsets begin
  if (entry_num_begin <= sizeof(uint16_t) * entry_num) {
    throw std::runtime_error("encoded vector size not enough");
  }
  offset_begin = entry_num_begin - sizeof(uint16_t) * entry_num;

  std::shared_ptr<Block> res_ptr = std::make_shared<Block>();

  // block data
  res_ptr->data_ = std::vector<uint8_t>(encoded.begin(), encoded.begin() + offset_begin);

  // offsets
  res_ptr->offsets_ = std::vector<uint16_t>(entry_num, 0);
  void *src = (void *)encoded.data() + offset_begin;
  for (size_t i = 0; i < entry_num; ++i) {
    memcpy(&res_ptr->offsets_[i], src, sizeof(uint16_t));
    src += sizeof(uint16_t);
  }

  return res_ptr;
}

std::string Block::get_key_at(size_t offset) const {
  size_t key_len_begin = offset, key_begin = offset + sizeof(uint16_t), key_end;
  uint16_t key_len;

  if (key_begin >= data_.size()) {
    return "";
  }

  memcpy(&key_len, data_.data() + key_len_begin, sizeof(uint16_t));
  key_end = key_begin + key_len;

  if (key_end >= data_.size()) {
    return "";
  }

  return std::string(data_.begin() + key_begin, data_.begin() + key_end);
}
std::string Block::get_value_at(size_t offset) const {
  size_t key_len_begin = offset, key_begin = offset + sizeof(uint16_t), value_len_begin,
         value_begin, value_end;
  uint16_t key_len, value_len;

  if (key_begin >= data_.size()) {
    return "";
  }
  memcpy(&key_len, data_.data() + key_len_begin, sizeof(uint16_t));
  value_len_begin = key_begin + key_len;
  value_begin = value_len_begin + sizeof(uint16_t);

  if (value_begin >= data_.size()) {
    return "";
  }
  memcpy(&value_len, data_.data() + value_len_begin, sizeof(uint16_t));
  value_end = value_begin + value_len;
  if (value_end >= data_.size()) {
    return "";
  }

  return std::string(data_.begin() + value_begin, data_.begin() + value_end);
}
uint64_t Block::get_tranc_id_at(size_t offset) const {
  size_t key_len_begin = offset, key_begin = offset + sizeof(uint16_t), value_len_begin,
         value_begin, tranc_id_begin;
  uint16_t key_len, value_len;

  if (key_begin >= data_.size()) {
    return 0;
  }
  memcpy(&key_len, data_.data() + key_len_begin, sizeof(uint16_t));
  value_len_begin = key_begin + key_len;
  value_begin = value_len_begin + sizeof(uint16_t);

  if (value_begin >= data_.size()) {
    return 0;
  }
  memcpy(&value_len, data_.data() + value_len_begin, sizeof(uint16_t));
  tranc_id_begin = value_begin + value_len;
  if (tranc_id_begin >= data_.size()) {
    return 0;
  }

  uint64_t tranc_id = 0;
  memcpy(&tranc_id, data_.data() + tranc_id_begin, sizeof(uint64_t));
  return tranc_id;
}
Block::Entry Block::get_entry_at(size_t offset) const {
  Entry entry;
  entry.key = get_key_at(offset);
  entry.value = get_value_at(offset);
  entry.tranc_id = get_tranc_id_at(offset);
  return entry;
}

std::string Block::get_first_key() {
  if (data_.empty() || offsets_.empty()) {
    return "";
  }

  uint16_t key_len;
  memcpy(&key_len, data_.data(), sizeof(uint16_t));
  std::string key(reinterpret_cast<char *>(data_.data() + sizeof(uint16_t)), key_len);
  return key;
}
bool Block::is_same_key(size_t idx, const std::string &target_key) const {
  if (idx >= offsets_.size()) {
    return false;
  }
  return get_key_at(offsets_[idx]) == target_key;
}
int Block::compare_key_at(size_t offset, const std::string &target) const {
  std::string key = get_key_at(offset);
  return key.compare(target);
}

int Block::adjust_idx_by_tranc_id(size_t id, uint64_t tranc_id) {
  int32_t idx = id;
  size_t cur_offset = get_offset_at(idx);
  std::string cur_key = get_key_at(cur_offset), key = cur_key;
  uint64_t cur_tranc_id = get_tranc_id_at(cur_offset);

  if (tranc_id == 0) {
    while (idx >= 0 && cur_key == key) {
      --idx;
      if (idx >= 0) {
        cur_offset = get_offset_at(idx);
        cur_key = get_key_at(cur_offset);
      }
    }
    ++idx;
    return idx;
  }

  if (cur_tranc_id == tranc_id) {
    return idx;
  }

  size_t num = offsets_.size();
  if (cur_tranc_id > tranc_id) {
    while (idx < num && cur_key == key && cur_tranc_id > tranc_id) {
      ++idx;
      if (idx < num) {
        cur_offset = get_offset_at(idx);
        cur_key = get_key_at(cur_offset);
        cur_tranc_id = get_tranc_id_at(cur_offset);
      }
    }
    if (idx < num && cur_key == key && cur_tranc_id <= tranc_id) {
      return idx;
    }
    return -1;
  }

  while (idx >= 0 && cur_key == key && cur_tranc_id < tranc_id) {
    --idx;
    if (idx >= 0) {
      cur_offset = get_offset_at(idx);
      cur_key = get_key_at(cur_offset);
      cur_tranc_id = get_tranc_id_at(cur_offset);
    }
  }
  if (idx >= 0 && cur_key == key && cur_tranc_id == tranc_id) {
    return idx;
  }
  return ++idx;
}

size_t Block::get_offset_at(size_t idx) const {
  if (idx >= offsets_.size()) {
    throw std::runtime_error("idx out of offsets range");
  }
  return offsets_[idx];
}
std::optional<size_t> Block::get_idx_binary(const std::string &key, uint64_t tranc_id) {
  int l = 0, r = offsets_.size() - 1, mid_idx;
  size_t mid_offset;
  std::string mid_key;

  while (l <= r) {
    mid_idx = (l + r) >> 1;
    mid_offset = get_offset_at(mid_idx);
    mid_key = get_key_at(mid_offset);
    if (mid_key == key) {
      mid_idx = adjust_idx_by_tranc_id(mid_idx, tranc_id);
      if (mid_idx == -1) {
        return std::nullopt;
      }
      return std::optional<size_t>(mid_idx);
    } else {
      if (mid_key.size() < key.size() || (mid_key.size() == key.size() && mid_key < key))
        l = mid_idx + 1;
      else
        r = mid_idx - 1;  // r may be less than 0
    }
  }
  return std::nullopt;
}
std::optional<std::string> Block::get_value_binary(const std::string &key, uint64_t tranc_id) {
  auto idx = get_idx_binary(key, tranc_id);
  if (!idx.has_value()) {
    return std::nullopt;
  }
  auto value = get_value_at(offsets_[*idx]);
  return std::make_optional(value);
}
std::optional<std::pair<std::string, uint64_t>> Block::get_value_tranc_binary(
    const std::string &key, uint64_t tranc_id) {
  auto idx = get_idx_binary(key, tranc_id);
  if (!idx.has_value()) {
    return std::nullopt;
  }
  auto value = get_value_at(offsets_[*idx]);
  auto trancid = get_tranc_id_at(offsets_[*idx]);
  return std::make_optional(std::make_pair(value, trancid));
}

bool Block::is_empty() const { return offsets_.empty(); }
size_t Block::size() const { return offsets_.size(); }
size_t Block::cur_size() const {
  return data_.size() + offsets_.size() * sizeof(uint16_t) + sizeof(uint16_t);
}

std::optional<std::pair<std::shared_ptr<BlockIterator>, std::shared_ptr<BlockIterator>>>
Block::iters_preffix(uint64_t tranc_id, const std::string &preffix) {
  int l, r, mid_idx, mid_offset;
  std::string mid_key;
  std::shared_ptr<BlockIterator> left_block_iter, right_block_iter;
  std::shared_ptr<Block> this_ptr = shared_from_this();

  // find left side (contains)
  l = 0;
  r = offsets_.size() - 1;
  while (l < r) {
    mid_idx = (l + r) >> 1;
    mid_offset = offsets_[mid_idx];
    mid_key = get_key_at(mid_offset);
    if (mid_key < preffix)
      l = mid_idx + 1;  // elements left to l is smaller than preffix
    else
      r = mid_idx;
  }
  left_block_iter = std::make_shared<BlockIterator>(this_ptr, l, 0);

  // find right side (doesn't contains, contains's next)
  l = 0;
  r = offsets_.size() - 1;
  while (l < r) {
    mid_idx = (l + r) >> 1;
    mid_offset = offsets_[mid_idx];
    mid_key = get_key_at(mid_offset);
    if (mid_key <= preffix)
      l = mid_idx + 1;  // elements left to l is smaller than or equal to preffix
    else
      r = mid_idx;
  }
  right_block_iter = std::make_shared<BlockIterator>(this_ptr, l, 0);

  return std::make_optional<
      std::pair<std::shared_ptr<BlockIterator>, std::shared_ptr<BlockIterator>>>(left_block_iter,
                                                                                 right_block_iter);
}
std::optional<std::pair<std::shared_ptr<BlockIterator>, std::shared_ptr<BlockIterator>>>
Block::get_monotony_predicate_iters(uint64_t tranc_id,
                                    std::function<int(const std::string &)> predicate) {
  int l, r, mid_idx, mid_offset;
  std::string mid_key;
  std::shared_ptr<BlockIterator> left_block_iter, right_block_iter;
  std::shared_ptr<Block> this_ptr = shared_from_this();

  // find left side (contains)
  l = 0;
  r = offsets_.size() - 1;
  while (l < r) {
    mid_idx = (l + r) >> 1;
    mid_offset = offsets_[mid_idx];
    mid_key = get_key_at(mid_offset);
    if (predicate(mid_key) > 0)
      l = mid_idx + 1;  // elements left to l is smaller than preffix
    else
      r = mid_idx;
  }
  left_block_iter = std::make_shared<BlockIterator>(this_ptr, l, 0);

  // find right side (doesn't contains, contains's next)
  l = 0;
  r = offsets_.size() - 1;
  while (l < r) {
    mid_idx = (l + r) >> 1;
    mid_offset = offsets_[mid_idx];
    mid_key = get_key_at(mid_offset);
    if (predicate(mid_key) >= 0)
      l = mid_idx + 1;  // elements left to l is smaller than or equal to preffix
    else
      r = mid_idx;
  }
  right_block_iter = std::make_shared<BlockIterator>(this_ptr, l, 0);

  return std::make_optional<
      std::pair<std::shared_ptr<BlockIterator>, std::shared_ptr<BlockIterator>>>(left_block_iter,
                                                                                 right_block_iter);
}

BlockIterator Block::begin(uint64_t tranc_id) {
  std::shared_ptr<Block> ptr = shared_from_this();
  return BlockIterator(ptr, 0, tranc_id);
}
BlockIterator Block::end() {
  std::shared_ptr<Block> ptr = shared_from_this();
  return BlockIterator(ptr, offsets_.size(), 0);
}
}  // namespace tiny_lsm