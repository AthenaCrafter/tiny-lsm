#include "../../include/block/block_iterator.h"

#include <cstdint>
#include <memory>
#include <stdexcept>

#include "../../include/block/block.h"

class Block;

namespace tiny_lsm {
// TODO: ASSERT block != nullptr
BlockIterator::BlockIterator(std::shared_ptr<Block> b, size_t index, uint64_t tranc_id)
    : block_(b), current_index_(index), tranc_id_(tranc_id) {
  current_ = std::make_shared<value_type>("", "");
  if (current_index_ < 0 || current_index_ >= block_->offsets_.size()) {
    return;
  }
  skip_by_tranc_id();
  update_current();
}
BlockIterator::BlockIterator(std::shared_ptr<Block> b, const std::string &key, uint64_t tranc_id)
    : block_(b), tranc_id_(tranc_id) {
  current_ = std::make_shared<value_type>("", "");
  auto idx = block_->get_idx_binary(key, tranc_id);
  if (!idx.has_value()) {
    return;
  }
  current_index_ = idx.value();
  skip_by_tranc_id();
  update_current();
}

BlockIterator::value_type BlockIterator::operator*() const { return *current_; }
BlockIterator::pointer BlockIterator::operator->() const { return current_.get(); }
BlockIterator &BlockIterator::operator++() {
  std::string pre_key = current_->first, cur_key;
  size_t cur_offset = 0;

  current_index_++;
  while (current_index_ < block_->offsets_.size()) {
    cur_offset = block_->get_offset_at(current_index_);
    cur_key = block_->get_key_at(cur_offset);
    if (pre_key != cur_key) {
      break;
    }
    current_index_++;
  }

  skip_by_tranc_id();
  update_current();
  return *this;
}

void BlockIterator::update_current() const {
  if (current_index_ < 0 || current_index_ >= block_->offsets_.size()) {
    return;
  }
  uint16_t cur_offset = block_->offsets_[current_index_];
  current_->first = block_->get_key_at(cur_offset);
  current_->second = block_->get_value_at(cur_offset);
}
void BlockIterator::skip_by_tranc_id() {
  std::string pre_key, cur_key;
  size_t cur_offset = 0;
  uint64_t cur_tranc_id = 0;

  if (tranc_id_ == 0) {
    return;
  }

  while (current_index_ < block_->offsets_.size()) {
    cur_offset = block_->get_offset_at(current_index_);
    pre_key = block_->get_key_at(cur_offset);
    while (current_index_ < block_->offsets_.size()) {
      cur_offset = block_->get_offset_at(current_index_);
      cur_key = block_->get_key_at(cur_offset);
      cur_tranc_id = block_->get_tranc_id_at(cur_offset);
      if (pre_key != cur_key || (pre_key == cur_key && cur_tranc_id <= tranc_id_)) {
        break;
      }
      ++current_index_;
    }
    if (pre_key == cur_key) {
      break;
    }
  }
}

bool BlockIterator::operator==(const BaseIterator &other) const {
  if (other.get_type() != IteratorType::BlockIterator) {
    return false;
  }
  const BlockIterator &block_other = dynamic_cast<const BlockIterator &>(other);
  return this->block_ == block_other.block_ && this->current_index_ == block_other.current_index_;
}
bool BlockIterator::operator!=(const BaseIterator &other) const { return !(*this == other); }

IteratorType BlockIterator::get_type() const { return IteratorType::BlockIterator; }
bool BlockIterator::is_valid() const {
  return current_index_ >= 0 && current_index_ < block_->offsets_.size();
}
bool BlockIterator::is_end() const { return current_index_ >= block_->offsets_.size(); }

uint64_t BlockIterator::get_tranc_id() const { return tranc_id_; }
}  // namespace tiny_lsm