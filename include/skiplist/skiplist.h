#pragma once
#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <shared_mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../iterator/iterator.h"

namespace tiny_lsm {

struct SkipListNode {
  std::string key_;
  std::string value_;
  uint64_t tranc_id_;
  std::vector<std::shared_ptr<SkipListNode>> forward_;
  std::vector<std::weak_ptr<SkipListNode>> backward_;

  SkipListNode(const std::string &k, const std::string &v, int level, uint64_t tranc_id)
      : key_(k),
        value_(v),
        forward_(level, nullptr),
        backward_(level, std::weak_ptr<SkipListNode>()),
        tranc_id_(tranc_id) {}

  void set_backward(int level, std::shared_ptr<SkipListNode> node) {
    backward_[level] = std::weak_ptr<SkipListNode>(node);
  }

  bool operator==(const SkipListNode &other) const {
    return key_ == other.key_ && value_ == other.value_ && tranc_id_ == other.tranc_id_;
  }
  bool operator!=(const SkipListNode &other) const { return !(*this == other); }

  bool operator<(const SkipListNode &other) const {
    if (key_ == other.key_) {
      return tranc_id_ > other.tranc_id_;
    }
    return key_ < other.key_;
  }
  bool operator>(const SkipListNode &other) const {
    if (key_ == other.key_) {
      // If both have same key, the one with larger trans_id has higher priority
      return tranc_id_ < other.tranc_id_;
    }
    return key_ > other.key_;
  }
};

class SkipListIterator : public BaseIterator {
 private:
  std::shared_ptr<SkipListNode> current{nullptr};
  std::shared_ptr<std::shared_lock<std::shared_mutex>> lock{
      nullptr};  // 持有读锁, 整个迭代器有效期间都持有读锁

 public:
  SkipListIterator() = default;
  SkipListIterator(std::shared_ptr<SkipListNode> node) : current(node), lock(nullptr) {}
  // SkipListIterator(std::shared_ptr<SkipListNode> node, std::shared_mutex &mutex): current(node),
  // lock(std::make_shared<std::shared_lock<std::shared_mutex>>(mutex)) {}

  value_type operator*() const override;
  BaseIterator &operator++() override;

  bool operator==(const BaseIterator &other) const override;
  bool operator!=(const BaseIterator &other) const override;

  IteratorType get_type() const override;
  bool is_end() const override;
  bool is_valid() const override;

  std::string get_key() const;
  std::string get_value() const;
  uint64_t get_tranc_id() const override;
};

class SkipList {
 private:
  std::shared_ptr<SkipListNode> head;
  int max_level;
  int current_level;
  size_t size_bytes = 0;
  // std::shared_mutex rw_mutex; // This lock appears to be redundant and can be controlled at upper
  // level

  std::uniform_int_distribution<> dis_01;
  std::uniform_int_distribution<> dis_level;
  std::mt19937 gen;

 private:
  int random_level();

 public:
  SkipList(int max_lvl = 16);
  ~SkipList() {
    // 析构函数需要确保没有其他线程访问
    // std::unique_lock<std::shared_mutex> lock(rw_mutex);
  }

  void put(const std::string &key, const std::string &value, uint64_t tranc_id);
  // tranc_id == 0 indicates transaction feature is disabled
  // otherwise, only query those whose tranc_ids are less than or equal to tranc_id
  SkipListIterator get(const std::string &key, uint64_t tranc_id);
  void remove(const std::string &key);

  // [key value trnac_id]
  std::vector<std::tuple<std::string, std::string, uint64_t>> flush();
  size_t get_size();
  void clear();

  SkipListIterator begin();
  SkipListIterator begin_preffix(const std::string &preffix);
  SkipListIterator end();
  SkipListIterator end_preffix(const std::string &preffix);

  std::optional<std::pair<SkipListIterator, SkipListIterator>> iters_monotony_predicate(
      std::function<int(const std::string &)> predicate);

  void print_skiplist();
};
}  // namespace tiny_lsm