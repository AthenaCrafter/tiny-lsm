#include "../../include/lsm/engine.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/logger/logger.h"
#include "../../include/lsm/level_iterator.h"
#include "../../include/sst/concact_iterator.h"
#include "../../include/sst/sst.h"
#include "../../include/sst/sst_iterator.h"
#include "block/block.h"
#include "iterator/iterator.h"
#include "lsm/two_merge_iterator.h"
#include "spdlog/spdlog.h"
#include "wal/record.h"

namespace tiny_lsm {

LSMEngine::LSMEngine(const std::string &data_dir) : data_dir_(data_dir) {
  init_spdlog_file();

  block_cache = std::make_shared<BlockCache>(TomlConfig::getInstance().getLsmBlockCacheCapacity(),
                                             TomlConfig::getInstance().getLsmBlockCacheK());

  // get all sst file path
  std::vector<std::string> sst_file_paths;
  for (const auto &entry : std::filesystem::directory_iterator(data_dir_)) {
    if (entry.is_regular_file()) {
      std::string filename = entry.path().filename().string();
      if (filename.find("sst") != std::string::npos) {
        sst_file_paths.push_back(data_dir_ + filename);
      }
    }
  }

  size_t cur_sst_id = 0, cur_level = 0;
  FileObj cur_fileobj;
  for (const auto &sst_file_path : sst_file_paths) {
    get_sst_id_level(sst_file_path, cur_sst_id, cur_level);
    cur_fileobj = FileObj::open(sst_file_path, false);

    ssts[cur_sst_id] = SST::open(cur_sst_id, std::move(cur_fileobj), block_cache);
    level_sst_ids[cur_level].push_back(cur_sst_id);

    if (cur_sst_id >= next_sst_id) {
      next_sst_id = cur_sst_id + 1;
    }
    if (cur_level > cur_max_level) {
      cur_max_level = cur_level;
    }
  }
  for (size_t i = 0; i <= cur_max_level; ++i) {
    std::sort(level_sst_ids[i].begin(), level_sst_ids[i].end());
  }
}
LSMEngine::~LSMEngine() {}

std::optional<std::pair<std::string, uint64_t>> LSMEngine::get_val_from_sst_(
    std::shared_ptr<SST> sst_ptr, const std::string &key, uint64_t tranc_id) {
  int32_t idx = sst_ptr->find_block_idx(key);
  if (idx == -1) {
    return std::nullopt;
  }
  auto block = sst_ptr->read_block(idx);
  if (block == nullptr) {
    return std::nullopt;
  }
  auto result = block->get_value_tranc_binary(key, tranc_id);
  return result;
}
std::optional<std::pair<std::string, uint64_t>> LSMEngine::sst_get_(const std::string &key,
                                                                    uint64_t tranc_id) {
  std::shared_ptr<SST> sst_ptr;

  if (level_sst_ids.size() == 0) {
    return std::nullopt;
  }

  // level = 0: new override old, tranc id , binary search
  // int32_t l = 0, r = level_sst_ids[0].size() - 1, mid = 0;
  // while(l <= r) {
  //   mid = (l + r) >> 1;
  //   sst_ptr = ssts[level_sst_ids[0][mid]];
  //   if(sst_ptr->min_tranc_id_ > tranc_id) {
  //     r = mid - 1;
  //   } else if(sst_ptr->max_tranc_id_ < tranc_id) {
  //     l = mid + 1;
  //   } else {
  //     auto res = get_val_from_sst_(sst_ptr, key, tranc_id);
  //     if(res.has_value()) {
  //       return res.value().first == ""? std::nullopt : res;
  //     }
  //     return res;
  //   }
  // }

  // level = 0: new override old, On
  for (const auto &sst_id : level_sst_ids[0]) {
    sst_ptr = ssts[sst_id];
    auto result = get_val_from_sst_(sst_ptr, key, tranc_id);
    if (result.has_value()) {
      return result.value().first == "" ? std::nullopt : result;
    }
  }

  // level > 0: binary search in same level, Ologn
  for (size_t i = 1; i <= cur_max_level; ++i) {
    int32_t l = 0, r = level_sst_ids[i].size() - 1, mid = 0;
    while (l <= r) {
      mid = (l + r) >> 1;
      sst_ptr = ssts[level_sst_ids[i][mid]];
      auto sst_first_key = sst_ptr->get_first_key();
      auto sst_last_key = sst_ptr->get_last_key();
      if (key.size() < sst_first_key.size() ||
          (key.size() == sst_first_key.size() && key < sst_first_key)) {
        r = mid - 1;
      } else if (key.size() > sst_last_key.size() ||
                 (key.size() == sst_last_key.size() && key > sst_last_key)) {
        l = mid + 1;
      } else {
        // if(sst_ptr->min_tranc_id_ > tranc_id || sst_ptr->max_tranc_id_ < tranc_id) {
        //   return std::nullopt;
        // }
        auto result = get_val_from_sst_(sst_ptr, key, tranc_id);
        if (result.has_value()) {
          return result.value().first == "" ? std::nullopt : result;
        }
        return result;
      }
    }
  }

  return std::nullopt;
}

std::optional<std::pair<std::string, uint64_t>> LSMEngine::get(const std::string &key,
                                                               uint64_t tranc_id) {
  auto skiplist_it = memtable.get(key, tranc_id);
  if (skiplist_it.is_valid()) {
    std::string value = skiplist_it.get_value();
    if (value == "") {
      return std::nullopt;
    }
    return std::optional<std::pair<std::string, uint64_t>>({value, tranc_id});
  }

  std::shared_lock<std::shared_mutex> slock(ssts_mtx);
  return sst_get_(key, tranc_id);
}
std::vector<std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>>
LSMEngine::get_batch(const std::vector<std::string> &keys, uint64_t tranc_id) {
  std::vector<std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>> res_ls;
  for (const auto &key : keys) {
    auto result = get(key, tranc_id);
    res_ls.push_back({key, result});
  }
  return res_ls;
}

void LSMEngine::get_sst_id_level(std::string path, size_t &sst_id, size_t &target_level) {
  size_t sst_pos = path.find("sst_");
  size_t dot_pos = path.find(".");

  if (sst_pos != std::string::npos && dot_pos != std::string::npos) {
    // sst_id
    std::string sst_id_str = path.substr(sst_pos + 4, dot_pos - sst_pos - 4);
    sst_id_str.erase(0, sst_id_str.find_first_not_of('0'));
    if (sst_id_str.empty()) sst_id_str = "0";
    sst_id = std::stoll(sst_id_str);

    // target_level
    std::string level_str = path.substr(dot_pos + 1);
    target_level = std::stoi(level_str);
  }
}
std::string LSMEngine::get_sst_path(size_t sst_id, size_t target_level) {
  // data_dir/sst_[sst_id].[level]
  std::stringstream ss;
  ss << data_dir_ << "/sst_" << std::setfill('0') << std::setw(32) << sst_id << '.' << target_level;
  return ss.str();
}

uint64_t LSMEngine::flush() {
  size_t block_size = TomlConfig::getInstance().getLsmBlockSize();
  SSTBuilder sstbuilder(block_size);

  size_t cur_sst_id = next_sst_id++;
  std::string sst_path = std::move(get_sst_path(cur_sst_id, 0));

  ssts[cur_sst_id] = memtable.flush_last(sstbuilder, sst_path, cur_sst_id, block_cache);
  level_sst_ids[0].push_back(cur_sst_id);
  return ssts[cur_sst_id]->get_tranc_id_range().second;
}

uint64_t LSMEngine::put(const std::string &key, const std::string &value, uint64_t tranc_id) {
  memtable.put(key, value, tranc_id);

  // memtable flush
  std::unique_lock<std::shared_mutex> sst_lock(ssts_mtx);
  uint64_t flushed_max_tranc_id = 0;
  size_t memtable_size = memtable.get_total_size();
  long long memtable_uplimit = TomlConfig::getInstance().getLsmTolMemSizeLimit();
  if (memtable_size > memtable_uplimit) {
    flushed_max_tranc_id = flush();
  }

  // level compact
  if (level_sst_ids[0].size() > TomlConfig::getInstance().getLsmSstLevelRatio()) {
    full_compact(0);
  }
  return flushed_max_tranc_id;
}
uint64_t LSMEngine::put_batch(const std::vector<std::pair<std::string, std::string>> &kvs,
                              uint64_t tranc_id) {
  memtable.put_batch(kvs, tranc_id);

  // memtable flush
  std::unique_lock<std::shared_mutex> sst_lock(ssts_mtx);
  uint64_t flushed_max_tranc_id = 0;
  size_t memtable_size = memtable.get_total_size();
  long long memtable_uplimit = TomlConfig::getInstance().getLsmTolMemSizeLimit();
  if (memtable_size > memtable_uplimit) {
    flushed_max_tranc_id = flush();
  }

  // level compact
  if (level_sst_ids[0].size() > TomlConfig::getInstance().getLsmSstLevelRatio()) {
    full_compact(0);
  }
  return flushed_max_tranc_id;
}

uint64_t LSMEngine::remove(const std::string &key, uint64_t tranc_id) {
  memtable.remove(key, tranc_id);

  // memtable flush
  std::unique_lock<std::shared_mutex> sst_lock(ssts_mtx);
  uint64_t flushed_max_tranc_id = 0;
  size_t memtable_size = memtable.get_total_size();
  long long memtable_uplimit = TomlConfig::getInstance().getLsmTolMemSizeLimit();
  if (memtable_size > memtable_uplimit) {
    flushed_max_tranc_id = flush();
  }

  // level compact
  if (level_sst_ids[0].size() > TomlConfig::getInstance().getLsmSstLevelRatio()) {
    full_compact(0);
  }
  return flushed_max_tranc_id;
}
uint64_t LSMEngine::remove_batch(const std::vector<std::string> &keys, uint64_t tranc_id) {
  memtable.remove_batch(keys, tranc_id);

  // memtable flush
  std::unique_lock<std::shared_mutex> sst_lock(ssts_mtx);
  uint64_t flushed_max_tranc_id = 0;
  size_t memtable_size = memtable.get_total_size();
  long long memtable_uplimit = TomlConfig::getInstance().getLsmTolMemSizeLimit();
  if (memtable_size > memtable_uplimit) {
    flushed_max_tranc_id = flush();
  }

  // level compact
  if (level_sst_ids[0].size() > TomlConfig::getInstance().getLsmSstLevelRatio()) {
    full_compact(0);
  }
  return flushed_max_tranc_id;
}

void LSMEngine::clear() {
  memtable.clear();
  level_sst_ids.clear();
  ssts.clear();
  try {
    for (const auto &entry : std::filesystem::directory_iterator(data_dir_)) {
      if (!entry.is_regular_file()) {
        continue;
      }
      std::filesystem::remove(entry.path());
      spdlog::info("LSMEngine -- clear file {} successfully.", entry.path().string());
    }
  } catch (const std::filesystem::filesystem_error &e) {
    spdlog::error("Error clearing directory: {}", e.what());
  }
}

std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>>
LSMEngine::lsm_iters_monotony_predicate(uint64_t tranc_id,
                                        std::function<int(const std::string &)> predicate) {
  // TwoMergeIterator
  return std::nullopt;
}

LevelIterator LSMEngine::begin(uint64_t tranc_id) {
  auto self_ptr = shared_from_this();
  return LevelIterator(self_ptr, 0);
}
LevelIterator LSMEngine::end() { return LevelIterator(); }

std::vector<std::shared_ptr<SST>> LSMEngine::full_l0_l1_compact(std::vector<size_t> &l0_ids,
                                                                std::vector<size_t> &l1_ids) {
  std::vector<SstIterator> l0_sstiter_vec;
  std::vector<std::shared_ptr<SST>> l1_sst_vec;

  // L0 - heap_iter
  for (auto &id : l0_ids) {
    if (ssts[id] == nullptr) {
      continue;
    }
    l0_sstiter_vec.push_back(ssts[id]->begin(0));
  }
  auto [l0_begin, l0_end] = SstIterator::merge_sst_iterator(l0_sstiter_vec, 0);
  std::shared_ptr<HeapIterator> l0_iter = std::make_shared<HeapIterator>(l0_begin);

  // L1 - concact_iter
  for (auto &id : l1_ids) {
    if (ssts[id] == nullptr) {
      continue;
    }
    l1_sst_vec.push_back(ssts[id]);
  }
  std::shared_ptr<ConcactIterator> l1_iter = std::make_shared<ConcactIterator>(l1_sst_vec, 0);

  // join - two_merge_iter
  TwoMergeIterator l0_l1_iter(l0_iter, l1_iter, 0);
  return gen_sst_from_iter(l0_l1_iter, get_sst_size(1), 1);
}
std::vector<std::shared_ptr<SST>> LSMEngine::full_common_compact(std::vector<size_t> &lx_ids,
                                                                 std::vector<size_t> &ly_ids,
                                                                 size_t level_y) {
  std::vector<std::shared_ptr<SST>> lx_sst_vec;
  std::vector<std::shared_ptr<SST>> ly_sst_vec;

  // Lx - concact_iter
  for (auto &id : lx_ids) {
    if (ssts[id] == nullptr) {
      continue;
    }
    lx_sst_vec.push_back(ssts[id]);
  }
  std::shared_ptr<ConcactIterator> lx_iter = std::make_shared<ConcactIterator>(lx_sst_vec, 0);

  // Ly - concact_iter
  for (auto &id : ly_ids) {
    if (ssts[id] == nullptr) {
      continue;
    }
    ly_sst_vec.push_back(ssts[id]);
  }
  std::shared_ptr<ConcactIterator> ly_iter = std::make_shared<ConcactIterator>(ly_sst_vec, 0);

  // join - two_merge_iter
  TwoMergeIterator lx_ly_iter(lx_iter, ly_iter, 0);
  return gen_sst_from_iter(lx_ly_iter, get_sst_size(level_y), level_y);
}

void LSMEngine::full_compact(size_t src_level) {
  if (src_level < 0 || src_level > cur_max_level) {
    return;
  }

  if (src_level == cur_max_level) {
    cur_max_level = src_level + 1;
  }

  // judge whether next level (dst level) needs compact, if so, compact next level first
  if (src_level < cur_max_level &&
      level_sst_ids[src_level + 1].size() > TomlConfig::getInstance().getLsmSstLevelRatio()) {
    full_compact(src_level + 1);
  }

  // get sst idx for both src and dst level
  auto &src_ids_dq = level_sst_ids[src_level];
  auto &dst_ids_dq = level_sst_ids[src_level + 1];
  std::vector<size_t> src_ids_vec = std::vector<size_t>(src_ids_dq.begin(), src_ids_dq.end());
  std::vector<size_t> dst_ids_vec = std::vector<size_t>(dst_ids_dq.begin(), dst_ids_dq.end());

  // compact level src and dst
  std::vector<std::shared_ptr<SST>> sst_vec;
  if (src_level == 0) {
    sst_vec = full_l0_l1_compact(src_ids_vec, dst_ids_vec);
  } else {  // includes cur_max_level level
    sst_vec = full_common_compact(src_ids_vec, dst_ids_vec, src_level + 1);
  }

  // clear ssts
  for (auto &idx : src_ids_vec) {
    ssts[idx]->del_sst();
    ssts.erase(idx);
  }
  for (auto &idx : dst_ids_vec) {
    ssts[idx]->del_sst();
    ssts.erase(idx);
  }

  // clear level_sst_ids
  src_ids_dq.clear();
  dst_ids_dq.clear();

  // add to ssts
  size_t cur_sst_id;
  for (auto &sst : sst_vec) {
    cur_sst_id = sst->get_sst_id();
    ssts[cur_sst_id] = sst;
    level_sst_ids[src_level + 1].push_back(cur_sst_id);
  }
}

std::vector<std::shared_ptr<SST>> LSMEngine::gen_sst_from_iter(TwoMergeIterator &iter,
                                                               size_t target_sst_size,
                                                               size_t target_level) {
  std::vector<std::shared_ptr<SST>> res;

  size_t block_size = TomlConfig::getInstance().getLsmBlockSize();
  SSTBuilder sstbuilder(block_size);
  size_t cur_sst_id;
  while (!iter.is_end()) {
    sstbuilder.add((*iter).first, (*iter).second, 0);
    if (sstbuilder.estimated_size() >= target_sst_size) {
      cur_sst_id = next_sst_id++;
      auto sst = sstbuilder.build(cur_sst_id, get_sst_path(cur_sst_id, target_level), block_cache);
      res.push_back(sst);
    }
    ++iter;
  }

  if (sstbuilder.estimated_size() > 0) {
    cur_sst_id = next_sst_id++;
    auto sst = sstbuilder.build(cur_sst_id, get_sst_path(cur_sst_id, target_level), block_cache);
    res.push_back(sst);
  }
  return res;
}

size_t LSMEngine::get_sst_size(size_t level) {
  return TomlConfig::getInstance().getLsmPerMemSizeLimit() *
         static_cast<size_t>(std::pow(TomlConfig::getInstance().getLsmSstLevelRatio(), level));
}

LSM::LSM(const std::string &data_dir) : data_dir_(data_dir) {
  if (data_dir_.empty()) {
    data_dir_ = ".";
  }

  // set Engine
  engine_ = std::make_shared<LSMEngine>(data_dir_);

  // set TrancManager
  tranc_manager_ = std::make_shared<TranManager>(data_dir_);

  // recover from wal
  recover_from_wal();

  // set WAL
  init_new_wal();

  tranc_manager_->set_engine(engine_);
  tranc_manager_->set_wal(wal_);
}
LSM::~LSM() { flush_all(); }

void LSM::recover_from_wal() {
  auto undo_tranc_records = WAL::recover(data_dir_, tranc_manager_->get_max_flushed_tranc_id());

  for (auto &[tranc_id, tranc_record] : undo_tranc_records) {
    for (auto &record : tranc_record) {
      if (record.getOperationType() == OperationType::PUT) {
        engine_->put(record.getKey(), record.getValue(), record.getTrancId());
      } else if (record.getOperationType() == OperationType::DELETE) {
        engine_->remove(record.getKey(), record.getTrancId());
      }
    }
  }
}
void LSM::init_new_wal() {
  auto buffer_size = TomlConfig::getInstance().getWalBufferSize();
  auto file_size_limit = TomlConfig::getInstance().getWalFileSizeLimit();
  auto clean_interval = TomlConfig::getInstance().getWalCleanInterval();
  auto checkpoint = tranc_manager_->get_max_flushed_tranc_id();
  wal_ = std::make_shared<WAL>(data_dir_, buffer_size, checkpoint, clean_interval, file_size_limit);
}

std::optional<std::string> LSM::get(const std::string &key, bool tranc_off) {
  auto tranc_id = tranc_off ? 0 : tranc_manager_->getNextTransactionId();
  auto result = engine_->get(key, tranc_id);

  if (result.has_value()) {
    return std::make_optional(result.value().first);
  }
  return std::nullopt;
}
std::vector<std::pair<std::string, std::optional<std::string>>> LSM::get_batch(
    const std::vector<std::string> &keys) {
  auto tranc_id = tranc_manager_->getNextTransactionId();

  auto batch_results = engine_->get_batch(keys, tranc_id);

  std::vector<std::pair<std::string, std::optional<std::string>>> results;
  for (const auto &[key, value] : batch_results) {
    if (value.has_value()) {
      results.emplace_back(key, std::make_optional(value.value().first));
    } else {
      results.emplace_back(key, std::nullopt);
    }
  }

  return results;
}

void LSM::put(const std::string &key, const std::string &value, bool tranc_off) {
  auto tranc_id = tranc_off ? 0 : tranc_manager_->getNextTransactionId();
  auto max_flushed_tranc_id = engine_->put(key, value, tranc_id);
  wal_->set_checkpoint(max_flushed_tranc_id);
  tranc_manager_->update_max_flushed_tranc_id(max_flushed_tranc_id);
}
void LSM::put_batch(const std::vector<std::pair<std::string, std::string>> &kvs) {
  auto tranc_id = tranc_manager_->getNextTransactionId();
  auto max_flushed_tranc_id = engine_->put_batch(kvs, tranc_id);
  wal_->set_checkpoint(max_flushed_tranc_id);
  tranc_manager_->update_max_flushed_tranc_id(max_flushed_tranc_id);
}

void LSM::remove(const std::string &key) {
  auto tranc_id = tranc_manager_->getNextTransactionId();
  auto max_flushed_tranc_id = engine_->remove(key, tranc_id);
  wal_->set_checkpoint(max_flushed_tranc_id);
  tranc_manager_->update_max_flushed_tranc_id(max_flushed_tranc_id);
}
void LSM::remove_batch(const std::vector<std::string> &keys) {
  auto tranc_id = tranc_manager_->getNextTransactionId();
  auto max_flushed_tranc_id = engine_->remove_batch(keys, tranc_id);
  wal_->set_checkpoint(max_flushed_tranc_id);
  tranc_manager_->update_max_flushed_tranc_id(max_flushed_tranc_id);
}

void LSM::clear() { engine_->clear(); }

void LSM::flush() { auto max_tranc_id = engine_->flush(); }
void LSM::flush_all() {
  while (engine_->memtable.get_total_size() > 0) {
    auto max_flushed_tranc_id = engine_->flush();
    wal_->set_checkpoint(max_flushed_tranc_id);
    tranc_manager_->update_max_flushed_tranc_id(max_flushed_tranc_id);
  }
}

LSM::LSMIterator LSM::begin(uint64_t tranc_id) { return engine_->begin(tranc_id); }
LSM::LSMIterator LSM::end() { return engine_->end(); }

std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>> LSM::lsm_iters_monotony_predicate(
    uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  return engine_->lsm_iters_monotony_predicate(tranc_id, predicate);
}

std::shared_ptr<TranContext> LSM::begin_tran(const IsolationLevel &isolation_level) {
  return tranc_manager_->new_tranc(isolation_level);
}

void LSM::set_log_level(const std::string &level) { reset_log_level(level); }
}  // namespace tiny_lsm