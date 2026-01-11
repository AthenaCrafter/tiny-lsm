#pragma once

#include <memory>

#include "../iterator/iterator.h"
#include "../sst/sst_iterator.h"

namespace tiny_lsm {

class TwoMergeIterator : public BaseIterator {
 private:
  std::shared_ptr<BaseIterator> it_a;
  std::shared_ptr<BaseIterator> it_b;
  uint64_t max_tranc_id_{0};
  mutable std::shared_ptr<value_type> current;

 public:
  TwoMergeIterator();
  TwoMergeIterator(std::shared_ptr<BaseIterator> it_a, std::shared_ptr<BaseIterator> it_b,
                   uint64_t max_tranc_id);

  value_type operator*() const override;
  pointer operator->() const;
  BaseIterator &operator++() override;

  bool operator==(const BaseIterator &other) const override;
  bool operator!=(const BaseIterator &other) const override;

  IteratorType get_type() const override;
  bool is_valid() const override;
  bool is_end() const override;

  uint64_t get_tranc_id() const override;

  void skip_by_tranc_id();
  void skip_it_b();
  bool choose_it_a();

 private:
  void update_current();
};
}  // namespace tiny_lsm