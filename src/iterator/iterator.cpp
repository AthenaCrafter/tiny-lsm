#include "../../include/iterator/iterator.h"
#include <tuple>
#include <vector>

namespace tiny_lsm {

bool operator<(const SearchItem &a, const SearchItem &b) {
  if(a.key_ == b.key_) {
    if(a.level_ == b.level_) { 
      if(a.idx_ == b.idx_) {
        return a.tranc_id_ > b.tranc_id_;
      }
      return a.idx_ < b.idx_;
    }
    return a.level_ < b.level_;
  }
  // return a.key_ < b.key_; // 5881 < 592
  if(a.key_.size() != b.key_.size()) {
    return a.key_.size() < b.key_.size();
  }
  return a.key_ < b.key_;
}
bool operator>(const SearchItem &a, const SearchItem &b) {
  if(a.key_ == b.key_) {
    if(a.level_ == b.level_) {
      if(a.idx_ == b.idx_) {
        return a.tranc_id_ < b.tranc_id_;
      }
      return a.idx_ > b.idx_;
    }
    return a.level_ > b.level_;
  }
  if(a.key_.size() != b.key_.size()) {
    return a.key_.size() > b.key_.size();
  }
  return a.key_ > b.key_;
}
bool operator==(const SearchItem &a, const SearchItem &b) {
  return a.key_ == b.key_ && a.idx_ == b.idx_  && a.tranc_id_ == b.tranc_id_;
}

// bug: remove ""? single check tranc_id? double check
// HeapIterator::HeapIterator() : max_tranc_id_(0), skip_delete_(true) {};
HeapIterator::HeapIterator() {
  current_ = std::make_shared<value_type>("","");
}
HeapIterator::HeapIterator(uint64_t max_tranc_id, bool skip_delete) : max_tranc_id_(max_tranc_id), skip_delete_(skip_delete) {
  current_ = std::make_shared<value_type>("","");
}
HeapIterator::HeapIterator(std::vector<SearchItem> &item_vec, uint64_t max_tranc_id, bool skip_delete) : max_tranc_id_(max_tranc_id), skip_delete_(skip_delete) {
  current_ = std::make_shared<value_type>("","");

  for(auto &item : item_vec) {
    items_.push(item);
  }

  while(!top_value_legal()) {
    skip_by_tranc_id();
    if(skip_delete) {
      // auto &del_key = items_.top().key_;
      auto del_key = items_.top().key_;
      items_.pop();
      while(!items_.empty() && items_.top().key_ == del_key) {
        items_.pop();
      }
    }
  }

  update_current();
}

HeapIterator::value_type HeapIterator::operator*() const {
  update_current();
  return *current_;
}
HeapIterator::pointer HeapIterator::operator->() const {
  update_current(); // must exists!!!!!!!
  return current_.get();
}
BaseIterator& HeapIterator::operator++() {
  if(!items_.empty()) {
    // remove all the searchitems whose key is equal to the top
    auto del_key = items_.top().key_;
    items_.pop();
    while(!items_.empty() && items_.top().key_ == del_key) {
      items_.pop();
    }

    while(!top_value_legal()) {
      skip_by_tranc_id();
      if(skip_delete_) {
        auto del_key = items_.top().key_; // must be ""
        while(!items_.empty() && items_.top().key_ == del_key) {
          items_.pop();
        }
      }
    }
  }
  update_current();
  return *this;
}

bool HeapIterator::operator==(const BaseIterator &other) const {
  if(other.get_type() != IteratorType::HeapIterator) {
    return false;
  }

  const HeapIterator &other2 = dynamic_cast<const HeapIterator&>(other);
  // bug: 未考虑items为空的情况
  if(items_.empty() && other2.items_.empty()) {
    return true;
  }
  if(items_.empty() || other2.items_.empty()) {
    return false;
  }
  return items_.top().key_ == other2->first && items_.top().value_ == other2->second;
}
bool HeapIterator::operator!=(const BaseIterator &other) const {
  return !(*this == other);
}

bool HeapIterator::top_value_legal() const {
  if(items_.empty()) {
    return true;
  }

  if(skip_delete_) {
    return items_.top().value_.size() > 0;
  }

  return max_tranc_id_ == 0 || items_.top().tranc_id_ <= max_tranc_id_;
}
void HeapIterator::update_current() const {
  if(!items_.empty()) {
    current_->first = items_.top().key_;
    current_->second = items_.top().value_;
  } else {
    current_->first = "";
    current_->second = "";
  }
}
void HeapIterator::skip_by_tranc_id() {
  if(max_tranc_id_ == 0) {
    return;
  }

  while(!items_.empty() && items_.top().tranc_id_ > max_tranc_id_) {
    items_.pop();
  }
}

IteratorType HeapIterator::get_type() const { return IteratorType::HeapIterator; }
bool HeapIterator::is_valid() const { return !items_.empty(); }
bool HeapIterator::is_end() const { return items_.empty(); }

uint64_t HeapIterator::get_tranc_id() const { return max_tranc_id_; }

} // namespace tiny_lsm