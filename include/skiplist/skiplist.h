#pragma once
#include "../iterator/iterator.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <shared_mutex>
#include <string>
#include <sys/types.h>
#include <tuple>
#include <utility>
#include <vector>

namespace tiny_lsm {

struct SkipListNode {
  std::string key_;
  std::string value_;
  uint64_t tranc_id_;
  std::vector<std::shared_ptr<SkipListNode>> forward_;
  std::vector<std::weak_ptr<SkipListNode>> backward_;
  
  SkipListNode(const std::string &k, const std::string &v, int level, uint64_t tranc_id)
      : key_(k), value_(v), forward_(level, nullptr), backward_(level, std::weak_ptr<SkipListNode>()), tranc_id_(tranc_id) {}
  
  void set_backward(int level, std::shared_ptr<SkipListNode> node) {
    backward_[level] = std::weak_ptr<SkipListNode>(node);
  }

  bool operator==(const SkipListNode &other) const {
    return key_ == other.key_ && value_ == other.value_ &&
           tranc_id_ == other.tranc_id_;
  }
  bool operator!=(const SkipListNode &other) const { return !(*this == other); }

  bool operator<(const SkipListNode &other) const {
    if (key_ == other.key_) {
      // key 相等时，trans_id 更大的优先级更高
      return tranc_id_ > other.tranc_id_;
    }
    return key_ < other.key_;
  }
  bool operator>(const SkipListNode &other) const {
    if (key_ == other.key_) {
      // key 相等时，trans_id 更大的优先级更高
      return tranc_id_ < other.tranc_id_;
    }
    return key_ > other.key_;
  }
};

class SkipListIterator : public BaseIterator {
public:
  SkipListIterator() : current(nullptr), lock(nullptr) {}
  SkipListIterator(std::shared_ptr<SkipListNode> node) : current(node) {}
  // SkipListIterator(std::shared_ptr<SkipListNode> node, std::shared_mutex &mutex): current(node), lock(std::make_shared<std::shared_lock<std::shared_mutex>>(mutex)) {}

  virtual value_type operator*() const override;
  virtual BaseIterator &operator++() override;
  
  virtual bool operator==(const BaseIterator &other) const override;
  virtual bool operator!=(const BaseIterator &other) const override;

  virtual IteratorType get_type() const override;
  virtual bool is_end() const override;
  virtual bool is_valid() const override;

  std::string get_key() const;
  std::string get_value() const;
  uint64_t get_tranc_id() const override;

private:
  std::shared_ptr<SkipListNode> current;
  std::shared_ptr<std::shared_lock<std::shared_mutex>> lock; // 持有读锁, 整个迭代器有效期间都持有读锁
};

class SkipList {
private:
  std::shared_ptr<SkipListNode> head;
  int max_level;
  int current_level;
  size_t size_bytes = 0; // 跳表当前占用的内存大小（字节数），用于跟踪内存使用
  // std::shared_mutex rw_mutex; // ! 目前看起来这个锁是冗余的, 在上层控制即可,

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

  // 这里不对 tranc_id 进行检查，由上层保证 tranc_id 的合法性
  void put(const std::string &key, const std::string &value, uint64_t tranc_id);
  // 事务 id 为0 表示没有开启事务
  // 否则只能查找事务 id 小于等于 tranc_id 的值
  SkipListIterator get(const std::string &key, uint64_t tranc_id);
  void remove(const std::string &key);

  // 将跳表数据刷出，返回有序键值对列表
  // value 为 真实 value 和 tranc_id 的二元组
  std::vector<std::tuple<std::string, std::string, uint64_t>> flush();
  size_t get_size();
  void clear();

  SkipListIterator begin();
  SkipListIterator begin_preffix(const std::string &preffix);
  SkipListIterator end();
  SkipListIterator end_preffix(const std::string &preffix);

  std::optional<std::pair<SkipListIterator, SkipListIterator>>
  iters_monotony_predicate(std::function<int(const std::string &)> predicate);

  void print_skiplist();
};
} // namespace tiny_lsm