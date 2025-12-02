#pragma once
#include "../block/block_iterator.h"
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace tiny_lsm {

class SstIterator;
class SST;

std::optional<std::pair<SstIterator, SstIterator>> 
sst_iters_monotony_predicate(std::shared_ptr<SST> sst, uint64_t tranc_id, 
                            std::function<int(const std::string &)> predicate);

class SstIterator : public BaseIterator {    
  friend SST;
  friend std::optional<std::pair<SstIterator, SstIterator>> 
  sst_iters_monotony_predicate(
    std::shared_ptr<SST> sst, uint64_t tranc_id, 
    std::function<int(const std::string &)> predicate);

private:
  std::shared_ptr<SST> m_sst;
  size_t m_block_idx;
  std::shared_ptr<BlockIterator> m_block_it;
  uint64_t max_tranc_id_;
  mutable std::optional<value_type> cached_value;

  void update_current() const;
  void set_block_idx(size_t idx);
  void set_block_it(std::shared_ptr<BlockIterator> it);

public:
  SstIterator(std::shared_ptr<SST> sst, uint64_t tranc_id); // 创建迭代器, 移动到第一个key
  SstIterator(std::shared_ptr<SST> sst, const std::string &key, uint64_t tranc_id); // 创建迭代器, 移动到指定key

  void seek_first();
  void seek(const std::string &key);

  std::string key();
  std::string value();

  virtual value_type operator*() const override;
  pointer operator->() const;

  virtual bool operator==(const BaseIterator &other) const override;
  virtual bool operator!=(const BaseIterator &other) const override;
  virtual BaseIterator &operator++() override;

  virtual IteratorType get_type() const override;
  virtual bool is_end() const override;
  virtual bool is_valid() const override;

  virtual uint64_t get_tranc_id() const override;

  static std::pair<HeapIterator, HeapIterator> merge_sst_iterator(std::vector<SstIterator> iter_vec, uint64_t tranc_id);
};
} // namespace tiny_lsm