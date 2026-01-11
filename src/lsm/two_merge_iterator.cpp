#include "../../include/lsm/two_merge_iterator.h"

#include <iostream>

namespace tiny_lsm {

TwoMergeIterator::TwoMergeIterator() { current = std::make_shared<value_type>("", ""); }
TwoMergeIterator::TwoMergeIterator(std::shared_ptr<BaseIterator> it_a,
                                   std::shared_ptr<BaseIterator> it_b, uint64_t max_tranc_id)
    : it_a(std::move(it_a)), it_b(std::move(it_b)), max_tranc_id_(max_tranc_id) {
  current = std::make_shared<value_type>("", "");
  skip_by_tranc_id();
  skip_it_b();
  update_current();
}

TwoMergeIterator::value_type TwoMergeIterator::operator*() const { return *current; }
TwoMergeIterator::pointer TwoMergeIterator::operator->() const { return current.get(); }
BaseIterator &TwoMergeIterator::operator++() {
  if (it_a->is_end() && it_b->is_end()) {
    return *this;
  }

  skip_by_tranc_id();
  skip_it_b();
  choose_it_a() ? ++(*it_a) : ++(*it_b);
  update_current();
  return *this;
}

bool TwoMergeIterator::operator==(const BaseIterator &other) const {
  if (other.get_type() != IteratorType::TwoMergeIterator) {
    return false;
  }
  const TwoMergeIterator &merge_other = dynamic_cast<const TwoMergeIterator &>(other);
  return this->it_a == merge_other.it_a && this->it_b == merge_other.it_b;
}
bool TwoMergeIterator::operator!=(const BaseIterator &other) const { return !(*this == other); }

IteratorType TwoMergeIterator::get_type() const { return IteratorType::TwoMergeIterator; }
bool TwoMergeIterator::is_valid() const {
  if (!it_a && !it_b) {
    return false;
  }
  if (!it_a) {
    return it_b->is_valid();
  }
  if (!it_b) {
    return it_a->is_valid();
  }
  return it_a->is_valid() || it_b->is_valid();
}
bool TwoMergeIterator::is_end() const {
  if (!it_a && !it_b) {
    return true;
  }
  if (!it_a) {
    return it_b->is_end();
  }
  if (!it_b) {
    return it_a->is_end();
  }
  return it_a->is_end() && it_b->is_end();
}

uint64_t TwoMergeIterator::get_tranc_id() const { return max_tranc_id_; }

void TwoMergeIterator::skip_by_tranc_id() {}
void TwoMergeIterator::skip_it_b() {
  if (!it_a->is_end() && !it_b->is_end() && (**it_a).first == (**it_b).first) {
    ++(*it_b);
  }
}
bool TwoMergeIterator::choose_it_a() {
  if (!it_a->is_end() && !it_b->is_end()) {
    auto it_a_key = (**it_a).first;
    auto it_b_key = (**it_b).first;
    if (it_a_key.size() != it_b_key.size()) {
      return it_a_key.size() < it_b_key.size();
    }
    return it_a_key < it_b_key;
  }
  return !it_a->is_end();
}

void TwoMergeIterator::update_current() {
  if (it_a->is_end() && it_b->is_end()) {
    return;
  }
  auto choose_a = choose_it_a();
  current->first = choose_a ? (**it_a).first : (**it_b).first;
  current->second = choose_a ? (**it_a).second : (**it_b).second;
}

}  // namespace tiny_lsm