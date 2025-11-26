#include "../../include/memtable/memtable.h"
#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/iterator/iterator.h"
#include "../../include/skiplist/skiplist.h"
#include "../../include/sst/sst.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace tiny_lsm {

class BlockCache;

MemTable::MemTable() : frozen_bytes(0) { current_table = std::make_shared<SkipList>(); }
MemTable::~MemTable() = default;

void MemTable::put_(const std::string &key, const std::string &value, uint64_t tranc_id) {
  long long uplimit = TomlConfig::getInstance().getLsmPerMemSizeLimit();
  
  current_table->put(key, value, tranc_id);
  if(current_table->get_size() >= uplimit) {
    frozen_cur_table_();
  }
}
void MemTable::put(const std::string &key, const std::string &value, uint64_t tranc_id) {
  long long uplimit = TomlConfig::getInstance().getLsmPerMemSizeLimit();
  
  std::shared_lock<std::shared_mutex> slock(cur_mtx);
  current_table->put(key, value, tranc_id);
  if(current_table->get_size() >= uplimit) {
    frozen_cur_table();
  }
}
void MemTable::put_batch(const std::vector<std::pair<std::string, std::string>> &kvs, uint64_t tranc_id) {
  long long uplimit = TomlConfig::getInstance().getLsmPerMemSizeLimit();

  std::shared_lock<std::shared_mutex> slock(cur_mtx);
  for(auto &[key, value] : kvs) {
    current_table->put(key, value, tranc_id);
    if(current_table->get_size() >= uplimit) {
      frozen_cur_table();
    }
  }
}

SkipListIterator MemTable::cur_get_(const std::string &key, uint64_t tranc_id) {
  return current_table->get(key, tranc_id);
}
SkipListIterator MemTable::frozen_get_(const std::string &key, uint64_t tranc_id) {
  SkipListIterator res;
  for(auto &frozen_table : frozen_tables) {
    res = frozen_table->get(key, tranc_id);
    if(res.is_valid()) {
      return res;
    }
  }
  return res;
}

SkipListIterator MemTable::get_(const std::string &key, uint64_t tranc_id) {
  SkipListIterator res = cur_get_(key, tranc_id);
  return res.is_valid()? res : frozen_get_(key, tranc_id);
}
SkipListIterator MemTable::get(const std::string &key, uint64_t tranc_id) {
  SkipListIterator res;

  std::shared_lock<std::shared_mutex> slock1(cur_mtx);
  res = cur_get_(key, tranc_id);
  if(res.is_valid()) {
    return res;
  }
  slock1.unlock();

  std::shared_lock<std::shared_mutex> slock2(frozen_mtx);
  res = frozen_get_(key, tranc_id);

  return res;
}
std::vector<std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>> MemTable::get_batch(const std::vector<std::string> &keys, uint64_t tranc_id) {
  spdlog::trace("MemTable--get_batch with {} keys", keys.size());

  std::vector<std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>> results;
  results.reserve(keys.size());

  // 先获取活跃表的锁, 如果某些键在活跃表中未找到，还需要查找冻结表
  std::shared_lock<std::shared_mutex> slock1(cur_mtx);
  for (size_t idx = 0; idx < keys.size(); idx++) {
    auto key = keys[idx];
    auto cur_res = cur_get_(key, tranc_id);
    if (cur_res.is_valid()) {
      results.emplace_back(key, std::make_pair(cur_res.get_value(), cur_res.get_tranc_id()));
    } else {
      results.emplace_back(key, std::nullopt);  // 如果活跃表中未找到，先占位
    }
  }
  if (!std::any_of(results.begin(), results.end(), [](const auto &result) {return !result.second.has_value();})) {
    for (auto &[key, value] : results) {
      if (!value.has_value()) {
        value = std::nullopt;
      }
    }
    return results;
  }
  slock1.unlock();

  std::shared_lock<std::shared_mutex> slock2(frozen_mtx);
  for (size_t idx = 0; idx < keys.size(); idx++) {
    if (results[idx].second.has_value()) {
      continue;
    }
    auto key = keys[idx];
    auto frozen_result = frozen_get_(key, tranc_id);
    if (frozen_result.is_valid()) {
      results[idx] = std::make_pair(key, std::make_pair(frozen_result.get_value(), frozen_result.get_tranc_id()));
    } else {
      results[idx] = std::make_pair(key, std::nullopt);
    }
  }

  return results;
}

void MemTable::remove_(const std::string &key, uint64_t tranc_id) {
  current_table->put(key, "", tranc_id);
}
void MemTable::remove(const std::string &key, uint64_t tranc_id) {
  std::shared_lock<std::shared_mutex> slock1(cur_mtx);
  current_table->put(key, "", tranc_id);
}
void MemTable::remove_batch(const std::vector<std::string> &keys, uint64_t tranc_id) {
  for(auto &key : keys) {
    remove(key, tranc_id);
  }
}

void MemTable::clear() {
  spdlog::info("MemTable--clear(): Clearing all tables");

  std::unique_lock<std::shared_mutex> lock1(cur_mtx);
  std::unique_lock<std::shared_mutex> lock2(frozen_mtx);
  frozen_tables.clear();
  current_table->clear();
}

// 将最老的 memtable 写入 SST, 并返回控制类
std::shared_ptr<SST> MemTable::flush_last(SSTBuilder &builder, std::string &sst_path, size_t sst_id, std::shared_ptr<BlockCache> block_cache) {
  spdlog::debug("MemTable--flush_last(): Starting to flush memtable to SST{}",
                sst_id);

  // 由于 flush 后需要移除最老的 memtable, 因此需要加写锁
  std::unique_lock<std::shared_mutex> lock(frozen_mtx);

  uint64_t max_tranc_id = 0;
  uint64_t min_tranc_id = UINT64_MAX;

  if (frozen_tables.empty()) {
    // 如果当前表为空，直接返回nullptr
    if (current_table->get_size() == 0) {
      spdlog::debug(
          "MemTable--flush_last(): Current table is empty, returning null");

      return nullptr;
    }
    // 将当前表加入到frozen_tables头部
    frozen_tables.push_front(current_table);
    frozen_bytes += current_table->get_size();
    // 创建新的空表作为当前表
    current_table = std::make_shared<SkipList>();
  }

  // 将最老的 memtable 写入 SST
  std::shared_ptr<SkipList> table = frozen_tables.back();
  frozen_tables.pop_back();
  frozen_bytes -= table->get_size();

  std::vector<std::tuple<std::string, std::string, uint64_t>> flush_data =
      table->flush();
  for (auto &[k, v, t] : flush_data) {
    max_tranc_id = std::max(t, max_tranc_id);
    min_tranc_id = std::min(t, min_tranc_id);
    builder.add(k, v, t);
  }
  auto sst = builder.build(sst_id, sst_path, block_cache);

  spdlog::info("MemTable--flush_last(): SST{} built successfully at '{}'",
               sst_id, sst_path);

  return sst;
}

void MemTable::frozen_cur_table_() {
  frozen_tables.insert(frozen_tables.begin(), current_table);
  frozen_bytes += current_table->get_size();
  current_table = std::make_shared<SkipList>();
}
void MemTable::frozen_cur_table() {
  std::shared_lock<std::shared_mutex> slock1(cur_mtx);
  std::shared_lock<std::shared_mutex> slock2(frozen_mtx); // assume the operator has obtained lock current_mtx, current -> frozen
  frozen_tables.insert(frozen_tables.begin(), current_table);
  frozen_bytes += current_table->get_size();
  current_table = std::make_shared<SkipList>();
}

size_t MemTable::get_cur_size() {
  std::shared_lock<std::shared_mutex> slock(cur_mtx);
  return current_table->get_size();
}
size_t MemTable::get_frozen_size() {
  std::shared_lock<std::shared_mutex> slock(frozen_mtx);
  return frozen_bytes;
}
size_t MemTable::get_total_size() {
  std::shared_lock<std::shared_mutex> slock1(cur_mtx);
  std::shared_lock<std::shared_mutex> slock2(frozen_mtx);
  return get_frozen_size() + get_cur_size();
}

void MemTable::print_table_() {
  std::cout << "cur table" << std::endl;
  current_table->print_skiplist();

  int table_idx = 0;
  for(auto table : frozen_tables) {
    std::cout << "frozen table: " << table_idx << std::endl;
    table->print_skiplist();
    table_idx++;
  }
}

HeapIterator MemTable::begin(uint64_t tranc_id) {
  std::shared_lock<std::shared_mutex> slock1(cur_mtx);
  std::shared_lock<std::shared_mutex> slock2(frozen_mtx);
  std::vector<SearchItem> item_vec;

  for(auto it = current_table->begin(); it != current_table->end(); ++it) {
    if(tranc_id != 0 && it.get_tranc_id() > tranc_id) {
      continue;
    }
    item_vec.emplace_back(it.get_key(), it.get_value(), 0, 0, it.get_tranc_id());
  }

  int table_idx = 1;
  for(auto table : frozen_tables) {
    for(auto it = table->begin(); it != table->end(); ++it) {
      if(tranc_id != 0 && it.get_tranc_id() > tranc_id) {
        continue;
      }
      item_vec.emplace_back(it.get_key(), it.get_value(), table_idx, 0, it.get_tranc_id());
    }
    ++table_idx;
  }
  return HeapIterator(item_vec, tranc_id, true);
}
HeapIterator MemTable::end() {
  return HeapIterator{};
}

HeapIterator MemTable::iters_preffix(const std::string &preffix, uint64_t tranc_id) {
  auto it = begin(0);
  while(!it.is_end()) {
    if(preffix <= it->first) { // [prefix, ]
      break;
    }
    ++it;
  }
  return it;
}
std::optional<std::pair<HeapIterator, HeapIterator>> MemTable::iters_monotony_predicate(uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  HeapIterator head, tail;

  auto cur = begin(0);
  while(!cur.is_end()) {
    if(predicate(cur->first) <= 0) { // [prefix, ]
      break;
    }
    ++cur;
  }
  head = cur;

  while(!cur.is_end()) {
    if(predicate(cur->first) < 0) { // [prefix, ]
      break;
    }
    ++cur;
  }
  tail = cur;

  return std::pair<HeapIterator, HeapIterator>{head, tail};
}
} // namespace tiny_lsm