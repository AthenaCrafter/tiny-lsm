#pragma once

#include <memory>
#include <vector>

#include "sst.h"
#include "sst_iterator.h"

namespace tiny_lsm {
class ConcactIterator : public BaseIterator {
 private:
  SstIterator cur_iter;
  size_t cur_idx;
  std::vector<std::shared_ptr<SST>> ssts;
  mutable std::shared_ptr<value_type> current;
  uint64_t max_tranc_id_;

 public:
  ConcactIterator(std::vector<std::shared_ptr<SST>> ssts, uint64_t tranc_id);

  std::string key() const;
  std::string value() const;

  value_type operator*() const override;
  pointer operator->() const;
  BaseIterator &operator++() override;

  bool operator==(const BaseIterator &other) const override;
  bool operator!=(const BaseIterator &other) const override;

  IteratorType get_type() const override;
  bool is_valid() const override;
  bool is_end() const override;

  void update_current() const;

  uint64_t get_tranc_id() const override;
};
}  // namespace tiny_lsm
