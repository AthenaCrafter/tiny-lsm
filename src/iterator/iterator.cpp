#include "../../include/iterator/iterator.h"
#include <tuple>
#include <vector>

namespace tiny_lsm {

bool operator<(const SearchItem &a, const SearchItem &b) {
  if(a.key_ == b.key_) {
    if(a.idx_ == b.idx_) {
      return a.tranc_id_ > b.tranc_id_;
    }
    return a.idx_ < b.idx_;
  }
  return a.key_ < b.key_;
}
bool operator>(const SearchItem &a, const SearchItem &b) {
  if(a.key_ == b.key_) {
    if(a.idx_ == b.idx_) {
      return a.tranc_id_ < b.tranc_id_;
    }
    return a.idx_ > b.idx_;
  }
  return a.key_ > b.key_;
}
bool operator==(const SearchItem &a, const SearchItem &b) {
  return a.key_ == b.key_ && a.idx_ == b.idx_  && a.tranc_id_ == b.tranc_id_;
}

//bug: remove ""? single check tranc_id? double check
// HeapIterator::HeapIterator() : max_tranc_id_(0), skip_delete_(true) {};
HeapIterator::HeapIterator(uint64_t max_tranc_id, bool skip_delete) : max_tranc_id_(max_tranc_id), skip_delete_(skip_delete) {};
HeapIterator::HeapIterator(std::vector<SearchItem> item_vec, uint64_t max_tranc_id, bool skip_delete) : max_tranc_id_(max_tranc_id), skip_delete_(skip_delete) {
  for(auto &item : item_vec) {
    items.push(item);
  }

  while(!top_value_legal()) {
    skip_by_tranc_id();
    if(skip_delete) {
      // auto &del_key = items.top().key_;
      auto del_key = items.top().key_;
      items.pop();
      while(!items.empty() && items.top().key_ == del_key) {
        items.pop();
      }
    }
  }

  update_current();
}

HeapIterator::pointer HeapIterator::operator->() const {
  update_current();
  return current.get();
}
HeapIterator::value_type HeapIterator::operator*() const {
  update_current();
  return *(current.get());
}
BaseIterator &HeapIterator::operator++() {
  if(!items.empty()) {
    // remove all the searchitems whose key is equal to the top
    auto del_key = items.top().key_;
    items.pop();
    while(!items.empty() && items.top().key_ == del_key) {
      items.pop();
    }

    while(!top_value_legal()) {
      skip_by_tranc_id();
      if(skip_delete_) {
        auto del_key = items.top().key_; // must be ""
        while(!items.empty() && items.top().key_ == del_key) {
          items.pop();
        }
      }
    }
  }
  update_current();
  return *this;
}

bool HeapIterator::operator==(const BaseIterator &other) const {
  // bug: 未考虑BaseIterator的多样性
  if(other.get_type() != IteratorType::HeapIterator) {
    return false;
  }

  const HeapIterator &other2 = dynamic_cast<const HeapIterator&>(other);

  // bug: 未考虑items为空的情况
  if(items.empty() && other2.items.empty()) {
    return true;
  }
  if(items.empty() || other2.items.empty()) {
    return false;
  }

  return items.top().key_ == other2->first && items.top().value_ == other2->second;
}
bool HeapIterator::operator!=(const BaseIterator &other) const {
  return !(*this == other);
}

bool HeapIterator::top_value_legal() const {
  if(items.empty()) {
    return true;
  }

  if(skip_delete_) {
    return items.top().value_.size() > 0;
  }

  return max_tranc_id_ == 0 || items.top().tranc_id_ <= max_tranc_id_;
}
void HeapIterator::update_current() const {
  if(!items.empty()) {
    current = std::make_shared<value_type>(items.top().key_, items.top().value_);
  } else {
    current.reset();
  }
}
void HeapIterator::skip_by_tranc_id() {
  if(max_tranc_id_ == 0) {
    return;
  }

  while(!items.empty() && items.top().tranc_id_ > max_tranc_id_) {
    items.pop();
  }
}

IteratorType HeapIterator::get_type() const { return IteratorType::HeapIterator; }
bool HeapIterator::is_end() const { return items.empty(); }
bool HeapIterator::is_valid() const { return !items.empty(); }

uint64_t HeapIterator::get_tranc_id() const { return max_tranc_id_; }

} // namespace tiny_lsm