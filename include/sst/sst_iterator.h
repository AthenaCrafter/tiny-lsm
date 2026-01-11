#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "../block/block_iterator.h"

namespace tiny_lsm {

class SstIterator;
class SST;

std::optional<std::pair<SstIterator, SstIterator>> sst_iters_monotony_predicate(
    std::shared_ptr<SST> sst, uint64_t tranc_id, std::function<int(const std::string &)> predicate);

class SstIterator : public BaseIterator {
  friend SST;
  friend std::optional<std::pair<SstIterator, SstIterator>> sst_iters_monotony_predicate(
      std::shared_ptr<SST> sst, uint64_t tranc_id,
      std::function<int(const std::string &)> predicate);

 private:
  std::shared_ptr<SST> m_sst_{nullptr};
  int32_t m_block_idx_{-1};
  std::shared_ptr<BlockIterator> m_block_it_{nullptr};
  uint64_t max_tranc_id_;
  mutable std::shared_ptr<value_type> current_{nullptr};

  void update_current() const;
  void set_block_idx(size_t idx);
  void set_block_it(std::shared_ptr<BlockIterator> it);

 public:
  SstIterator(std::shared_ptr<SST> sst, uint64_t tranc_id);
  SstIterator(std::shared_ptr<SST> sst, const std::string &key, uint64_t tranc_id);

  void seek_first();
  void seek(const std::string &key);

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

  uint64_t get_tranc_id() const override;

  static std::pair<HeapIterator, HeapIterator> merge_sst_iterator(std::vector<SstIterator> iter_vec,
                                                                  uint64_t tranc_id);
};
}  // namespace tiny_lsm