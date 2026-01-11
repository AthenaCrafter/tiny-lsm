#pragma once
#include <memory>
#include <optional>
#include <shared_mutex>

#include "../iterator/iterator.h"

namespace tiny_lsm {

class LSMEngine;

class LevelIterator : public BaseIterator {
 private:
  std::shared_ptr<LSMEngine> engine_;
  std::vector<std::shared_ptr<BaseIterator>> iter_vec_;
  size_t cur_idx_;
  uint64_t max_tranc_id_;
  mutable std::shared_ptr<value_type> current_;
  std::shared_lock<std::shared_mutex> rlock_;

 public:
  LevelIterator() = default;
  LevelIterator(std::shared_ptr<LSMEngine> engine_, uint64_t max_tranc_id);

  BaseIterator::value_type operator*() const override;
  BaseIterator::pointer operator->() const;
  BaseIterator &operator++() override;

  bool operator==(const BaseIterator &other) const override;
  bool operator!=(const BaseIterator &other) const override;

  IteratorType get_type() const override;
  bool is_valid() const override;
  bool is_end() const override;

  uint64_t get_tranc_id() const override;

 private:
  void update_current() const;
  std::pair<size_t, std::string> get_min_key_idx() const;
  void skip_key(const std::string &key);
};
}  // namespace tiny_lsm
