#include "../../include/block/block_cache.h"

#include <chrono>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "../../include/block/block.h"

namespace tiny_lsm {
BlockCache::BlockCache(size_t capacity, size_t k) : capacity_(capacity), k_(k) {}

std::shared_ptr<Block> BlockCache::get(int sst_id, int block_id) {
  ++total_requests_;
  // 1. 查询map是否存在
  // 2. 不存在返回空
  // 3. 存在，更新访问，返回
  std::pair<int, int> key{sst_id, block_id};
  auto cache_item_it = cache_map_.find(key);
  if (cache_item_it == cache_map_.end()) {
    return nullptr;
  }
  update_access_count(cache_item_it->second);
  ++hit_requests_;
  return cache_item_it->second->cache_block;
}

void BlockCache::put(int sst_id, int block_id, std::shared_ptr<Block> block) {
  // 1. 查询map是否存在
  // 2. 存在，连同get3+4更新
  // 3. 不存在
  // 3.1 满？
  // 3.1.1 less 不为空，淘汰末尾
  // 3.1.2 less 为空，淘汰末尾
  // 3.2 写入新cache item

  std::pair<int, int> key{sst_id, block_id};
  auto cache_item_it = cache_map_.find(key);
  if (cache_item_it != cache_map_.end()) {
    cache_item_it->second->cache_block = block;
    update_access_count(cache_item_it->second);
    return;
  }

  if (cache_list_less_k.size() + cache_list_greater_k.size() >= capacity_) {
    std::list<CacheItem>::iterator erase_item_it;
    std::pair<int, int> erase_key;
    if (!cache_list_less_k.empty()) {
      erase_item_it = --cache_list_less_k.end();
      erase_key = {erase_item_it->sst_id, erase_item_it->block_id};
      cache_list_less_k.erase(erase_item_it);
    } else {
      erase_item_it = --cache_list_greater_k.end();
      erase_key = {erase_item_it->sst_id, erase_item_it->block_id};
      cache_list_greater_k.erase(erase_item_it);
    }
    cache_map_.erase(erase_key);
  }

  cache_list_less_k.emplace_front(sst_id, block_id, block, 1);
  cache_map_.insert({key, cache_list_less_k.begin()});
  return;
}

double BlockCache::hit_rate() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return total_requests_ == 0 ? 0.0 : static_cast<double>(hit_requests_) / total_requests_;
}

void BlockCache::update_access_count(std::list<CacheItem>::iterator it) {
  // 1. 在less链表
  // 1.1 访问次数k-1，迁移到greater链表开头
  // 1.2 访问次数<k-1，移到less链表开头
  // 2. 存在，在greater链表，移到greater链表开头
  auto it_access_cnt = it->access_count;
  if (it_access_cnt < k_) {
    if (it_access_cnt == k_ - 1) {
      cache_list_greater_k.splice(cache_list_greater_k.begin(), cache_list_less_k, it);
    } else {
      cache_list_less_k.splice(cache_list_less_k.begin(), cache_list_less_k, it);
    }
  } else {
    cache_list_greater_k.splice(cache_list_greater_k.begin(), cache_list_greater_k, it);
  }
}
}  // namespace tiny_lsm