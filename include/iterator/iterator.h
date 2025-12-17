#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <queue>
#include <string>
#include <utility>

namespace tiny_lsm {

enum class IteratorType {
  SkipListIterator,
  HeapIterator,
  BlockIterator,
  SstIterator,
  ConcactIterator,
  TwoMergeIterator,
  LevelIterator,
  Undefined,
};

class BaseIterator {
public:
  using value_type = std::pair<std::string, std::string>;
  using pointer = value_type*;
  using reference = value_type&;

  virtual value_type operator*() const = 0;
  virtual BaseIterator& operator++() = 0;

  virtual bool operator==(const BaseIterator &other) const = 0;
  virtual bool operator!=(const BaseIterator &other) const = 0;

  virtual IteratorType get_type() const = 0;
  virtual bool is_valid() const = 0;
  virtual bool is_end() const = 0;

  virtual uint64_t get_tranc_id() const = 0;
};

class SstIterator;

struct SearchItem {
  std::string key_;
  std::string value_;
  int idx_;
  int level_;
  uint64_t tranc_id_;

  SearchItem() = default;
  SearchItem(std::string k, std::string v, int i, int l, uint64_t tranc_id)
      : key_(std::move(k)), value_(std::move(v)), idx_(i), level_(l), tranc_id_(tranc_id) {}
};

bool operator<(const SearchItem &a, const SearchItem &b);
bool operator>(const SearchItem &a, const SearchItem &b);
bool operator==(const SearchItem &a, const SearchItem &b);

class HeapIterator : public BaseIterator {
  friend class SstIterator;

public:
  HeapIterator();
  HeapIterator(uint64_t max_tranc_id, bool skip_delete);
  HeapIterator(std::vector<SearchItem> &item_vec, uint64_t max_tranc_id, bool skip_delete);
  
  value_type operator*() const override;
  pointer operator->() const;
  BaseIterator& operator++() override;

  bool operator==(const BaseIterator &other) const override;
  bool operator!=(const BaseIterator &other) const override;

  IteratorType get_type() const override;
  bool is_valid() const override;
  bool is_end() const override;

  uint64_t get_tranc_id() const override;

private:
  bool top_value_legal() const;
  void update_current() const;
  void skip_by_tranc_id();  // Skip the IDs of currently invisible transactions (if transaction functionality is enabled)

private:
  std::priority_queue<SearchItem, std::vector<SearchItem>, std::greater<SearchItem>> items_;
  mutable std::shared_ptr<value_type> current_{nullptr};
  bool skip_delete_{false};
  uint64_t max_tranc_id_{0};
};

} // namespace tiny_lsm