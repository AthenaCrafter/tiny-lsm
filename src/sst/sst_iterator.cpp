#include "../../include/sst/sst_iterator.h"

#include <sys/types.h>

#include <cstddef>
#include <optional>
#include <stdexcept>

#include "../../include/sst/sst.h"

namespace tiny_lsm {

SstIterator find_first_key_in_block(std::shared_ptr<SST> sst, int block_idx,
                                    std::function<int(const std::string &)> predicate, bool first) {
  std::shared_ptr<Block> block_ptr = sst->read_block(block_idx);
  auto res = block_ptr->get_monotony_predicate_iters(0, predicate);
  auto res_pair = res.value();
  std::string res_key = first ? (*res_pair.first)->first : (*res_pair.second)->first;
  return SstIterator(sst, res_key, 0);
}
std::optional<std::pair<SstIterator, SstIterator>> sst_iters_monotony_predicate(
    std::shared_ptr<SST> sst, uint64_t tranc_id,
    std::function<int(const std::string &)> predicate) {
  int l, r, mid;
  int head_block_idx, tail_block_idx;

  // find first block whose last key satisfies predicate
  l = 0;
  r = sst->meta_entries.size() - 1;
  while (l < r) {
    mid = (l + r) >> 1;
    if (predicate(sst->meta_entries[mid].last_key_) > 0)
      l = mid + 1;
    else
      r = mid;
  }
  if (l == sst->meta_entries.size() - 1 && predicate(sst->meta_entries[l].last_key_) > 0) {
    return std::nullopt;
  }
  head_block_idx = l;

  // find last block whose first key satisfies predicate
  l = 0;
  r = sst->meta_entries.size() - 1;
  while (l < r) {
    mid = (l + r + 1) >> 1;
    if (predicate(sst->meta_entries[mid].first_key_) < 0)
      r = mid - 1;
    else
      l = mid;
  }
  if (l == 0 && predicate(sst->meta_entries[l].first_key_) < 0) {
    return std::nullopt;
  }
  tail_block_idx = l;

  if (head_block_idx > tail_block_idx) {
    return std::nullopt;
  }

  SstIterator head_sst_iter = find_first_key_in_block(sst, head_block_idx, predicate, true);
  SstIterator tail_sst_iter = find_first_key_in_block(sst, tail_block_idx, predicate, false);

  return std::optional<std::pair<SstIterator, SstIterator>>({head_sst_iter, tail_sst_iter});
}

SstIterator::SstIterator(std::shared_ptr<SST> sst, uint64_t tranc_id)
    : m_sst_(sst), max_tranc_id_(tranc_id) {
  if (sst == nullptr) {
    return;
  }
  current_ = std::make_shared<value_type>("", "");
  seek_first();
  update_current();
}
SstIterator::SstIterator(std::shared_ptr<SST> sst, const std::string &key, uint64_t tranc_id)
    : m_sst_(sst), max_tranc_id_(tranc_id) {
  if (sst == nullptr) {
    return;
  }
  current_ = std::make_shared<value_type>("", "");
  seek(key);
  update_current();
}

void SstIterator::set_block_idx(size_t idx) { m_block_idx_ = idx; }
void SstIterator::set_block_it(std::shared_ptr<BlockIterator> it) { m_block_it_ = it; }

void SstIterator::seek_first() {
  m_block_idx_ = 0;
  std::shared_ptr<Block> block_ptr = m_sst_->read_block(m_block_idx_);
  m_block_it_ = std::make_shared<BlockIterator>(block_ptr, 0, max_tranc_id_);
}
void SstIterator::seek(const std::string &key) {
  m_block_idx_ = m_sst_->find_block_idx(key);
  // no block contains key
  if (m_block_idx_ == -1) {
    return;
  }

  std::shared_ptr<Block> block_ptr = m_sst_->read_block(m_block_idx_);
  m_block_it_ = std::make_shared<BlockIterator>(block_ptr, key, max_tranc_id_);
}

std::string SstIterator::key() const {
  if (m_block_it_ == nullptr) {
    throw std::runtime_error("Iterator is invalid");
  }
  return (*m_block_it_)->first;
}
std::string SstIterator::value() const {
  if (m_block_it_ == nullptr) {
    throw std::runtime_error("Iterator is invalid");
  }
  return (*m_block_it_)->second;
}

SstIterator::value_type SstIterator::operator*() const { return *current_; }
SstIterator::pointer SstIterator::operator->() const { return current_.get(); }
BaseIterator &SstIterator::operator++() {
  if (m_block_it_ == nullptr) {
    return *this;
  }
  ++(*m_block_it_);
  // block end, turn to next block
  if (m_block_it_->is_end()) {
    m_block_idx_++;
    // only has next block can change
    if (m_block_idx_ < m_sst_->num_blocks()) {
      std::shared_ptr<Block> block_ptr = m_sst_->read_block(m_block_idx_);
      m_block_it_ = std::make_shared<BlockIterator>(block_ptr, 0, max_tranc_id_);
    }
  }
  update_current();
  return *this;
}

bool SstIterator::operator==(const BaseIterator &other) const {
  if (other.get_type() != IteratorType::SstIterator) {
    return false;
  }
  const SstIterator &sst_other = dynamic_cast<const SstIterator &>(other);
  return this->m_sst_ == sst_other.m_sst_ && this->m_block_it_ == sst_other.m_block_it_;
}
bool SstIterator::operator!=(const BaseIterator &other) const { return !(*this == other); }

IteratorType SstIterator::get_type() const { return IteratorType::SstIterator; }
bool SstIterator::is_valid() const {
  return m_block_it_ && m_block_idx_ < m_sst_->num_blocks() && !m_block_it_->is_end();
}
bool SstIterator::is_end() const { return !m_block_it_ || m_block_idx_ == m_sst_->num_blocks(); }

uint64_t SstIterator::get_tranc_id() const { return max_tranc_id_; }

void SstIterator::update_current() const {
  if (m_block_it_ && !m_block_it_->is_end()) {
    current_->first = (*m_block_it_)->first;
    current_->second = (*m_block_it_)->second;
  }
}

std::pair<HeapIterator, HeapIterator> SstIterator::merge_sst_iterator(
    std::vector<SstIterator> iter_vec, uint64_t tranc_id) {
  if (iter_vec.empty()) {
    return std::make_pair(HeapIterator(), HeapIterator());
  }

  HeapIterator it_begin;
  for (auto &iter : iter_vec) {
    while (iter.is_valid() && !iter.is_end()) {
      it_begin.items_.emplace(iter.key(), iter.value(), -iter.m_sst_->get_sst_id(), 0,
                              tranc_id);  // 此处的level暂时没有作用, 都作用于同一层的比较
      ++iter;
    }
  }
  return std::make_pair(it_begin, HeapIterator());
}
}  // namespace tiny_lsm