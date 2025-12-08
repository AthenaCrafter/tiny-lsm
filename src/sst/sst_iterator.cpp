#include "../../include/sst/sst_iterator.h"
#include "../../include/sst/sst.h"
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <sys/types.h>

namespace tiny_lsm {

SstIterator find_first_key_in_block(std::shared_ptr<SST> sst, int block_idx, std::function<int(const std::string&)> predicate, bool first) {
  std::shared_ptr<Block> block_ptr = sst->read_block(block_idx);
  auto res = block_ptr->get_monotony_predicate_iters(0, predicate);
  auto res_pair = res.value();
  std::string res_key = first? (*res_pair.first)->first : (*res_pair.second)->first;
  return SstIterator(sst, res_key, 0);
}
std::optional<std::pair<SstIterator, SstIterator>> sst_iters_monotony_predicate(
    std::shared_ptr<SST> sst, uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  
  int l, r, mid;
  int head_block_idx, tail_block_idx;

  // find first block whose last key satisfies predicate
  l = 0; r = sst->meta_entries.size()-1;
  while(l < r) {
    mid = (l + r) >> 1;
    if(predicate(sst->meta_entries[mid].last_key) > 0) l = mid + 1;
    else r = mid;
  }
  if(l == sst->meta_entries.size()-1 && predicate(sst->meta_entries[l].last_key) > 0) {
    return std::nullopt;
  }
  head_block_idx = l;

  // find last block whose first key satisfies predicate
  l = 0; r = sst->meta_entries.size()-1;
  while(l < r) {
    mid = (l + r + 1) >> 1;
    if(predicate(sst->meta_entries[mid].first_key) < 0) r = mid - 1;
    else l = mid;
  }
  if(l == 0 && predicate(sst->meta_entries[l].first_key) < 0) {
    return std::nullopt;
  }
  tail_block_idx = l;

  if(head_block_idx > tail_block_idx) {
    return std::nullopt;
  }

  SstIterator head_sst_iter = find_first_key_in_block(sst, head_block_idx, predicate, true);
  SstIterator tail_sst_iter = find_first_key_in_block(sst, tail_block_idx, predicate, false);

  return std::optional<std::pair<SstIterator, SstIterator>>({head_sst_iter, tail_sst_iter});
}

SstIterator::SstIterator(std::shared_ptr<SST> sst, uint64_t tranc_id)
    : m_sst(sst), m_block_idx(0), m_block_it(nullptr), max_tranc_id_(tranc_id) {
  if (m_sst) {
    seek_first();
  }
}
SstIterator::SstIterator(std::shared_ptr<SST> sst, const std::string &key, uint64_t tranc_id)
    : m_sst(sst), m_block_idx(0), m_block_it(nullptr), max_tranc_id_(tranc_id) {
  if (m_sst) {
    seek(key);
  }
}

void SstIterator::set_block_idx(size_t idx) { m_block_idx = idx; }
void SstIterator::set_block_it(std::shared_ptr<BlockIterator> it) { m_block_it = it; }

void SstIterator::seek_first() {
  m_block_idx = 0;
  std::shared_ptr<Block> block_ptr = m_sst->read_block(m_block_idx);
  m_block_it = std::make_shared<BlockIterator>(block_ptr, 0, 0);
}
void SstIterator::seek(const std::string &key) {
  m_block_idx = m_sst->find_block_idx(key);
  if(m_block_idx == -1) { // no block contains key 
    return;
  }

  std::shared_ptr<Block> block_ptr = m_sst->read_block(m_block_idx);
  m_block_it = std::make_shared<BlockIterator>(block_ptr, key, 0);
}

std::string SstIterator::key() {
  if (!m_block_it) {
    throw std::runtime_error("Iterator is invalid");
  }
  return (*m_block_it)->first;
}
std::string SstIterator::value() {
  if (!m_block_it) {
    throw std::runtime_error("Iterator is invalid");
  }
  return (*m_block_it)->second;
}

SstIterator::value_type SstIterator::operator*() const {
  update_current();
  if(!cached_value.has_value()) {
    return {};
  }
  return cached_value.value();
}
SstIterator::pointer SstIterator::operator->() const {
  update_current();
  if(!cached_value.has_value()) {
    return nullptr;
  }
  return &cached_value.value();
}
BaseIterator& SstIterator::operator++() {
  ++(*m_block_it);
  // block end, turn to next block
  if(m_block_it->is_end()) {
    m_block_idx++;
    // only has next block can change
    if(m_block_idx < m_sst->num_blocks()) {
      std::shared_ptr<Block> block_ptr = m_sst->read_block(m_block_idx);
      m_block_it = std::make_shared<BlockIterator>(block_ptr, 0, 0);
    }
  }
  return *this;
}

bool SstIterator::operator==(const BaseIterator &other) const {
  if(other.get_type() != IteratorType::SstIterator) {
    return false;
  }
  const SstIterator &sst_other = dynamic_cast<const SstIterator&>(other);
  return this->m_sst == sst_other.m_sst && this->m_block_it == sst_other.m_block_it;
}
bool SstIterator::operator!=(const BaseIterator &other) const {
  return !(*this == other);
}

IteratorType SstIterator::get_type() const { return IteratorType::SstIterator; }
bool SstIterator::is_valid() const { return m_block_it && !m_block_it->is_end() && m_block_idx < m_sst->num_blocks(); }
bool SstIterator::is_end() const { return !m_block_it; }

uint64_t SstIterator::get_tranc_id() const { return max_tranc_id_; }

void SstIterator::update_current() const {
  if (!cached_value && m_block_it && !m_block_it->is_end()) {
    cached_value = *(*m_block_it);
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
      it_begin.items.emplace(
          iter.key(), iter.value(), -iter.m_sst->get_sst_id(), 0,
          tranc_id); // ! 此处的level暂时没有作用, 都作用于同一层的比较
      ++iter;
    }
  }
  return std::make_pair(it_begin, HeapIterator());
}
} // namespace tiny_lsm