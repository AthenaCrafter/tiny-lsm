#include "../../include/sst/concact_iterator.h"

namespace tiny_lsm {

ConcactIterator::ConcactIterator(std::vector<std::shared_ptr<SST>> ssts, uint64_t tranc_id)
    : ssts(ssts), cur_iter(nullptr, tranc_id), cur_idx(0), max_tranc_id_(tranc_id) {
  if (!this->ssts.empty()) {
    cur_iter = ssts[0]->begin(max_tranc_id_);
  }
  current = std::make_shared<std::pair<std::string, std::string>>("", "");
}

std::string ConcactIterator::key() const { return cur_iter.key(); }
std::string ConcactIterator::value() const { return cur_iter.value(); }

ConcactIterator::value_type ConcactIterator::operator*() const {
  update_current();
  return *current;
}
ConcactIterator::pointer ConcactIterator::operator->() const {
  update_current();
  return current.get();
}
BaseIterator &ConcactIterator::operator++() {
  if (cur_iter.is_valid() && !cur_iter.is_end()) {
    ++cur_iter;
  } else {
    cur_idx++;
    if (cur_idx < ssts.size()) {
      cur_iter = ssts[cur_idx]->begin(max_tranc_id_);
    }
  }
  update_current();
  return *this;
}

bool ConcactIterator::operator==(const BaseIterator &other) const {
  if (other.get_type() != IteratorType::ConcactIterator) {
    return false;
  }
  const ConcactIterator &concact_other = dynamic_cast<const ConcactIterator &>(other);
  return this->cur_iter == concact_other.cur_iter;
}
bool ConcactIterator::operator!=(const BaseIterator &other) const { return !(*this == other); }

IteratorType ConcactIterator::get_type() const { return IteratorType::ConcactIterator; }
bool ConcactIterator::is_valid() const { return !cur_iter.is_end() && cur_iter.is_valid(); }
bool ConcactIterator::is_end() const { return cur_idx >= ssts.size() && cur_iter.is_end(); }

void ConcactIterator::update_current() const {
  current->first = cur_iter->first;
  current->second = cur_iter->second;
}

uint64_t ConcactIterator::get_tranc_id() const { return max_tranc_id_; }
}  // namespace tiny_lsm