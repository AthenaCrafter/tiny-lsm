#include "../../include/skiplist/skiplist.h"
#include <cstdint>
#include <iostream>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace tiny_lsm {

// ++ 先移动，后返回
BaseIterator &SkipListIterator::operator++() {
  if(current) {
    current = current->forward_[0];
  }
  return *this;
}

// 迭代器相同：是否指向同一个对象，内容相同也不行，必须是地址相同
// 对象相同：比较对象的值是否相同
bool SkipListIterator::operator==(const BaseIterator &other) const {
  const SkipListIterator* node = static_cast<const SkipListIterator*>(&other);
  return current == node->current;
}
bool SkipListIterator::operator!=(const BaseIterator &other) const {
  const SkipListIterator* node = static_cast<const SkipListIterator*>(&other);
  return current != node->current;
}

SkipListIterator::value_type SkipListIterator::operator*() const {
  return {current->key_, current->value_};
}

IteratorType SkipListIterator::get_type() const { return IteratorType::SkipListIterator; }

bool SkipListIterator::is_valid() const { return current && !current->key_.empty(); }
bool SkipListIterator::is_end() const { return current == nullptr; }

std::string SkipListIterator::get_key() const { return current->key_; }
std::string SkipListIterator::get_value() const { return current->value_; }
uint64_t SkipListIterator::get_tranc_id() const { return current->tranc_id_; }


SkipList::SkipList(int max_lvl) : max_level(max_lvl), current_level(1) {
  spdlog::trace("begin init construct");
  head = std::make_shared<SkipListNode>("", "", max_level, 0);
  dis_01 = std::uniform_int_distribution<>(0, 1);
  dis_level = std::uniform_int_distribution<>(0, (1 << max_lvl) - 1);
  gen = std::mt19937(std::random_device()());
}

int SkipList::random_level() {
  int level = 0, num = dis_level(gen);
  while(num && (num & 1)) {
    num >>= 1;
    level++;
  }
  return level == max_level? level-1 : level;
}

void SkipList::put(const std::string &key, const std::string &value, uint64_t tranc_id) {
  spdlog::trace("SkipList--put({}, {}, {})", key, value, tranc_id);

  std::shared_ptr<SkipListNode> node = nullptr, pre, cur, last = head;
  int target_level = random_level();

  // you don't know whether the key exists, use update_path to record node whose pointer would be new node
  std::vector<std::shared_ptr<SkipListNode>> update_path(max_level); // reserve max_level

  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    cur = last->forward_[i];

    while(cur && key > cur->key_) {
      pre = cur;
      cur = cur->forward_[i];
    }

    if(cur && key == cur->key_) {
      size_bytes = size_bytes - cur->value_.length() + value.length();
      node = cur;
      node->value_ = value;
      node->tranc_id_ = tranc_id;
      break;
    }
    
    last = pre;
    update_path[i] = pre;
  }

  // not exist
  if(!node) {
    node = std::make_shared<SkipListNode>(key, value, target_level+1, tranc_id);

    // target level more than current level
    if(target_level >= current_level) {
      for(int i = target_level; i >= current_level; --i) {
        update_path[i] = head;
      }
      current_level = target_level + 1;
    }

    // insert point field
    for(int i = target_level; i >= 0; --i) {
      pre = update_path[i];
      cur = pre->forward_[i];

      pre->forward_[i] = node;
      node->backward_[i] = pre; // skiplistnode构造函数backward_未初始化，数组访问越界
      if(cur) {
        cur->backward_[i] = node;
        node->forward_[i] = cur;
      }
    }
    size_bytes += key.length() + value.length() + sizeof(uint64_t);
  }
}
SkipListIterator SkipList::get(const std::string &key, uint64_t tranc_id) {
  spdlog::trace("SkipList--get({})", key);

  std::shared_ptr<SkipListNode> last = head, pre, cur;
  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    cur = last->forward_[i];
    while(cur && key > cur->key_) {
      pre = cur;
      cur = cur->forward_[i];
    }
    if(cur && key == cur->key_) {
      return SkipListIterator{cur};
    }
    last = pre;
  }
  return SkipListIterator{};
}
void SkipList::remove(const std::string &key) {
  std::shared_ptr<SkipListNode> target, nxt, cur;
  std::weak_ptr<SkipListNode> pre, last = head;
  int target_level = -1;

  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    if (auto shared_last = last.lock()) {
      cur = shared_last->forward_[i];
    }

    while(cur && key > cur->key_) {
      pre = cur;
      cur = cur->forward_[i];
    }

    if(cur && key == cur->key_) {
      target = cur;
      target_level = i;
      break;
    }
    last = pre;
  }

  if(target_level != -1) {
    size_bytes -= (target->key_.length() + target->value_.length() + sizeof(uint64_t));

    for(int i = target_level; i >= 0; --i) {
      pre = target->backward_[i];
      nxt = target->forward_[i];

      if(auto shared_pre = pre.lock()) {
        shared_pre->forward_[i] = nxt;
      }

      if(nxt) {
        nxt->backward_[i] = pre;
      }
    }

    // do not need delete target; wise pointer can release resource automatically
    // forget to pull down current level

    // use i = target_level, randominsertremove test failed
    // some level below target_level whose head node's nxt pointer maybe nullptr
    int i = current_level-1;  
    // int i = target_level;
    while(i > 0) {
      if(head->forward_[i]) {
        break;
      }
      --i;
    }
    current_level = i+1;
  }
}

// 刷盘时直接遍历最底层链表
std::vector<std::tuple<std::string, std::string, uint64_t>> SkipList::flush() {
  // std::shared_lock<std::shared_mutex> slock(rw_mutex);
  spdlog::debug("SkipList--flush(): Starting to flush skiplist data");

  std::vector<std::tuple<std::string, std::string, uint64_t>> data;
  auto node = head->forward_[0];
  while (node) {
    data.emplace_back(node->key_, node->value_, node->tranc_id_);
    node = node->forward_[0];
  }

  spdlog::debug("SkipList--flush(): Flushed {} entries", data.size());

  return data;
}

size_t SkipList::get_size() {
  // std::shared_lock<std::shared_mutex> slock(rw_mutex);
  return size_bytes;
}
void SkipList::clear() {
  // std::unique_lock<std::shared_mutex> lock(rw_mutex);
  head = std::make_shared<SkipListNode>("", "", max_level, 0);
  size_bytes = 0;
}

SkipListIterator SkipList::begin() {
  // return SkipListIterator(head->forward[0], rw_mutex);
  return SkipListIterator(head->forward_[0]);
}
SkipListIterator SkipList::end() {
  return SkipListIterator(); // 使用空构造函数
}

SkipListIterator SkipList::begin_preffix(const std::string &preffix) {
  std::shared_ptr<SkipListNode> pre, cur, last = head;

  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    cur = last->forward_[i];

    // prefix > cur jump, let node left to cur is less than prefix
    while(cur && cur->key_.compare(0, preffix.size(), preffix) < 0) { 
      pre = cur;
      cur = cur->forward_[i];
    }

    last = pre;
  }
  return SkipListIterator{cur};
}
SkipListIterator SkipList::end_preffix(const std::string &preffix) {
  std::shared_ptr<SkipListNode> pre, cur, last = head;

  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    cur = last->forward_[i];

    // prefix >= cur jump, let node left to cur is less and equal to prefix
    while(cur && cur->key_.compare(0, preffix.size(), preffix) <= 0) {
      pre = cur;
      cur = cur->forward_[i];
    }

    last = pre;
  }

  return SkipListIterator{cur};
}

std::optional<std::pair<SkipListIterator, SkipListIterator>>
SkipList::iters_monotony_predicate(std::function<int(const std::string &)> predicate) {
  std::shared_ptr<SkipListNode> target, pre, cur, last = head;
  SkipListIterator begin, end;

  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    cur = last->forward_[i];

    while(cur && predicate(cur->key_) == 1) {  // key > cur
      pre = cur;
      cur = cur->forward_[i];
    }

    last = pre;
  }
  
  if(!cur) {
    return std::nullopt;
  }
  begin = SkipListIterator{cur};

  last = head;
  for(int i = current_level-1; i >= 0; --i) {
    pre = last;
    cur = last->forward_[i];
    while(cur && predicate(cur->key_) >= 0) { // 1 or 0
      pre = cur;
      cur = cur->forward_[i];
    }
    last = pre;
  }
  end = SkipListIterator{cur};

  return std::pair<SkipListIterator, SkipListIterator>{begin, end};
}

void SkipList::print_skiplist() {
  for (int level = 0; level < current_level; level++) {
    std::cout << "Level " << level << ": ";
    auto current = head->forward_[level];
    while (current) {
      std::cout << current->key_;
      current = current->forward_[level];
      if (current) {
        std::cout << " -> ";
      }
    }
    std::cout << std::endl;
  }
  std::cout << std::endl;
}
} // namespace tiny_lsm