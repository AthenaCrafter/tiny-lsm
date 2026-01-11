#pragma once

#include <sys/types.h>

#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "block.h"

namespace tiny_lsm {

struct CacheItem {
  int sst_id;
  int block_id;
  std::shared_ptr<Block> cache_block;
  uint64_t access_count{1};
};

struct pair_hash {
  template <class T1, class T2>
  std::size_t operator()(const std::pair<T1, T2> &p) const {
    auto hash1 = std::hash<T1>{}(p.first);
    auto hash2 = std::hash<T2>{}(p.second);
    return hash1 ^ hash2;
  }
};

struct pair_equal {
  template <class T1, class T2>
  bool operator()(const std::pair<T1, T2> &lhs, const std::pair<T1, T2> &rhs) const {
    return lhs.first == rhs.first && lhs.second == rhs.second;
  }
};

class BlockCache {
 public:
  BlockCache(size_t capacity, size_t k);
  ~BlockCache() = default;

  std::shared_ptr<Block> get(int sst_id, int block_id);

  void put(int sst_id, int block_id, std::shared_ptr<Block> data);

  double hit_rate() const;

 private:
  size_t capacity_;
  size_t k_;
  mutable std::mutex mutex_;

  std::list<CacheItem> cache_list_greater_k;
  std::list<CacheItem> cache_list_less_k;

  std::unordered_map<std::pair<int, int>, std::list<CacheItem>::iterator, pair_hash, pair_equal>
      cache_map_;

  void update_access_count(std::list<CacheItem>::iterator it);

  mutable size_t total_requests_ = 0;
  mutable size_t hit_requests_ = 0;
};
}  // namespace tiny_lsm