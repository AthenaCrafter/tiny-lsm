#pragma once

#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "../iterator/iterator.h"

namespace tiny_lsm {
class Block;

class BlockIterator : public BaseIterator {
 private:
  std::shared_ptr<Block> block_{nullptr};
  int32_t current_index_{-1};
  uint64_t tranc_id_;
  mutable std::shared_ptr<value_type> current_{nullptr};

 private:
  void update_current() const;
  void skip_by_tranc_id();

 public:
  BlockIterator(std::shared_ptr<Block> b, size_t index, uint64_t tranc_id);
  BlockIterator(std::shared_ptr<Block> b, const std::string &key, uint64_t tranc_id);

  pointer operator->() const;
  value_type operator*() const override;
  BlockIterator &operator++() override;

  bool operator==(const BaseIterator &other) const override;
  bool operator!=(const BaseIterator &other) const override;

  IteratorType get_type() const override;
  bool is_valid() const override;
  bool is_end() const override;

  uint64_t get_tranc_id() const override;
};
}  // namespace tiny_lsm
