#include "../../include/block/block_iterator.h"
#include "../../include/block/block.h"
#include <cstdint>
#include <memory>
#include <stdexcept>

class Block;

namespace tiny_lsm {
// BlockIterator::BlockIterator(std::shared_ptr<Block> b, uint64_t tranc_id)
//     : block(b), current_index(0), tranc_id_(tranc_id), cached_value(std::nullopt) {
//   skip_by_tranc_id();
// }
BlockIterator::BlockIterator(std::shared_ptr<Block> b, size_t index, uint64_t tranc_id) 
    : block(b), current_index(index), tranc_id_(tranc_id), cached_value(std::nullopt) {
  if(current_index == -1) {
    current_index = block->offsets.size();
  }
  skip_by_tranc_id();
  update_current();
}
BlockIterator::BlockIterator(std::shared_ptr<Block> b, const std::string &key, uint64_t tranc_id)
    : block(b), tranc_id_(tranc_id), cached_value(std::nullopt) {
  auto idx = block->get_idx_binary(key, tranc_id);
  if (!idx.has_value()) {
    return;
  }
  current_index = *idx;
  skip_by_tranc_id();
  update_current();
}

BlockIterator::pointer BlockIterator::operator->() const {
  return &cached_value.value();
}
BlockIterator::value_type BlockIterator::operator*() const {
  return cached_value.value();
}
BlockIterator &BlockIterator::operator++() {
  current_index++;
  update_current();
  return *this;
}
void BlockIterator::update_current() const {
  if(block->offsets.size() == 0) {
    return;
  }
  uint16_t cur_offset = block->offsets[current_index]; 
  std::string key = block->get_key_at(cur_offset);
  std::string value = block->get_value_at(cur_offset);
  cached_value.emplace(key, value);
}
void BlockIterator::skip_by_tranc_id() {
}

bool BlockIterator::operator==(const BlockIterator &other) const {
  return this->block == other.block && this->current_index == other.current_index;
}
bool BlockIterator::operator!=(const BlockIterator &other) const {
  return !(*this == other);
}

bool BlockIterator::is_end() { return current_index == block->offsets.size(); }

} // namespace tiny_lsm