#include "../../include/lsm/engine.h"
#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/logger/logger.h"
#include "../../include/lsm/level_iterator.h"
#include "../../include/sst/concact_iterator.h"
#include "../../include/sst/sst.h"
#include "../../include/sst/sst_iterator.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>
#include <filesystem>

namespace tiny_lsm {

LSMEngine::LSMEngine(std::string path) : data_dir(path) {
  init_spdlog_file();

  block_cache = std::make_shared<BlockCache>(
    TomlConfig::getInstance().getLsmBlockCacheCapacity(),
    TomlConfig::getInstance().getLsmBlockCacheK());
  
  // get all sst file
  std::vector<std::string> sst_file_paths;
  for (const auto& entry : std::filesystem::directory_iterator(data_dir)) {
    if (entry.is_regular_file()) {
      std::string filename = entry.path().filename().string();
      sst_file_paths.push_back(data_dir + filename);
    }
  }

  size_t cur_sst_id = 0, cur_level = 0;
  FileObj cur_fileobj;
  for(const auto& sst_file_path : sst_file_paths) {
    get_sst_id_level(sst_file_path, cur_sst_id, cur_level);
    cur_fileobj = FileObj::open(sst_file_path, false);
    ssts[cur_sst_id] = SST::open(cur_sst_id, std::move(cur_fileobj), block_cache);
    level_sst_ids[cur_level].push_back(cur_sst_id);
    if(cur_sst_id >= next_sst_id) {
      next_sst_id = cur_sst_id + 1;
    }
    if(cur_level > cur_max_level) {
      cur_max_level = cur_level;
    }
  }
}
LSMEngine::~LSMEngine() {
  // size_t block_size = TomlConfig::getInstance().getLsmBlockSize();
  // SSTBuilder sstbuilder = SSTBuilder(block_size, false);

  // while(memtable.get_total_size() > 0) {
  //   size_t cur_sst_id = next_sst_id++;
  //   std::string sst_path = std::move(get_sst_path(cur_sst_id, cur_max_level));
  //   memtable.flush_last(sstbuilder, sst_path, cur_sst_id, nullptr);
  // }
}

std::optional<std::pair<std::string, uint64_t>> 
LSMEngine::get_val_from_sst_(std::shared_ptr<SST> sst_ptr, const std::string &key, uint64_t tranc_id) {
  size_t idx = sst_ptr->find_block_idx(key);
  if(idx == -1) {
    return std::nullopt;
  }
  auto block = sst_ptr->read_block(idx);
  if(block == nullptr) {
    return std::nullopt;
  }
  auto value = block->get_value_binary(key, 0);
  if(!value.has_value()) {
    return std::nullopt;
  }
  return std::optional<std::pair<std::string, uint64_t>>({value.value(), 0});
}
std::optional<std::pair<std::string, uint64_t>>
LSMEngine::sst_get_(const std::string &key, uint64_t tranc_id) {
  std::shared_ptr<SST> sst_ptr;

  if(level_sst_ids.size() == 0) {
    return std::nullopt;
  }

  // level 0: new override old, On
  for(const auto& sst_id : level_sst_ids[0]) {
    sst_ptr = ssts[sst_id];
    auto res = get_val_from_sst_(sst_ptr, key, tranc_id);
    if(res.has_value()) {
      return res.value().first == ""? std::nullopt : res;
    }
  }

  // >level 0: binary search in same level, Ologn
  for(size_t i = 1; i < cur_max_level; ++i) {
    size_t l = 0, r = level_sst_ids[i].size() - 1, mid = 0;
    while(l < r) {
      mid = (l + r) >> 1;
      sst_ptr = ssts[mid];
      if(key < sst_ptr->get_first_key()) {
        r = mid - 1;
      } else if(key > sst_ptr->get_last_key()) {
        l = mid + 1;
      } else {
        auto res = get_val_from_sst_(sst_ptr, key, tranc_id);
        if(res.has_value()) {
          return res;
        }
      }
    } 
  }
  
  return std::nullopt;
}
std::optional<std::pair<std::string, uint64_t>> 
LSMEngine::get(const std::string &key, uint64_t tranc_id) {
  auto skiplist_it = memtable.get(key, tranc_id);
  if(skiplist_it.is_valid()) {
    std::string value = skiplist_it.get_value();
    if(value == "") {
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
  for(const auto& key : keys) {
    auto res = get(key, tranc_id);
    res_ls.push_back({key, res});
    // res_ls.emplace_back(key, res);
  }
  return res_ls;
}

void LSMEngine::get_sst_id_level(std::string path, size_t &sst_id, size_t &target_level) {
  size_t sst_pos = path.find("sst_");
  size_t dot_pos = path.find(".");

  if (sst_pos != std::string::npos && dot_pos != std::string::npos) {
    // sst_id
    std::string sst_id_str = path.substr(sst_pos+4, dot_pos-sst_pos-4);
    sst_id_str.erase(0, sst_id_str.find_first_not_of('0'));
    if (sst_id_str.empty()) sst_id_str = "0";
    sst_id = std::stoll(sst_id_str);
    
    // target_level
    std::string level_str = path.substr(dot_pos+1);
    target_level = std::stoi(level_str);
  }
}
std::string LSMEngine::get_sst_path(size_t sst_id, size_t target_level) {
  // data_dir/sst_[sst_id].[level]
  std::stringstream ss;
  ss << data_dir << "/sst_" << std::setfill('0') << std::setw(32) << sst_id << '.' << target_level;
  return ss.str();
}

uint64_t LSMEngine::flush() {
  size_t block_size = TomlConfig::getInstance().getLsmBlockSize();
  SSTBuilder sstbuilder = SSTBuilder(block_size, false);

  size_t cur_sst_id = next_sst_id++;
  std::string sst_path = std::move(get_sst_path(cur_sst_id, cur_max_level));
  
  memtable.flush_last(sstbuilder, sst_path, cur_sst_id, nullptr);
  return cur_sst_id;
}

uint64_t LSMEngine::put(const std::string &key, const std::string &value, uint64_t tranc_id) {
  memtable.put(key, value, tranc_id);
  
  // std::shared_lock<std::shared_mutex> sst_lock(ssts_mtx);
  size_t memtable_size = memtable.get_total_size();
  long long memtable_uplimit_size = TomlConfig::getInstance().getLsmPerMemSizeLimit();
  if(memtable_size > memtable_uplimit_size) {
    return flush();
  }
  return 0;
}
uint64_t LSMEngine::put_batch(const std::vector<std::pair<std::string, std::string>> &kvs, uint64_t tranc_id) {
  for(auto& [key, val] : kvs) {
    put(key, val, tranc_id);
  }
}

uint64_t LSMEngine::remove(const std::string &key, uint64_t tranc_id) {
  put(key, "", tranc_id);
}
uint64_t LSMEngine::remove_batch(const std::vector<std::string> &keys, uint64_t tranc_id) {
  for(auto& key : keys) {
    remove(key, tranc_id);
  }
}

void LSMEngine::clear() {
  memtable.clear();
  level_sst_ids.clear();
  ssts.clear();
  // 清空当前文件夹的所有内容
  try {
    for (const auto &entry : std::filesystem::directory_iterator(data_dir)) {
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
LSMEngine::lsm_iters_monotony_predicate(uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  // TODO: Lab 4.7 谓词查询
  return std::nullopt;
}

Level_Iterator LSMEngine::begin(uint64_t tranc_id) {
  // TODO: Lab 4.7
  throw std::runtime_error("Not implemented");
}
Level_Iterator LSMEngine::end() {
  // TODO: Lab 4.7
  throw std::runtime_error("Not implemented");
}

void LSMEngine::full_compact(size_t src_level) {
  // TODO: Lab 4.5 负责完成整个 full compact
  // ? 你可能需要控制`Compact`流程需要递归地进行
}

std::vector<std::shared_ptr<SST>>
LSMEngine::full_l0_l1_compact(std::vector<size_t> &l0_ids,
                              std::vector<size_t> &l1_ids) {
  // TODO: Lab 4.5 负责完成 l0 和 l1 的 full compact
  return {};
}

std::vector<std::shared_ptr<SST>>
LSMEngine::full_common_compact(std::vector<size_t> &lx_ids,
                               std::vector<size_t> &ly_ids, size_t level_y) {
  // TODO: Lab 4.5 负责完成其他相邻 level 的 full compact

  return {};
}

std::vector<std::shared_ptr<SST>>
LSMEngine::gen_sst_from_iter(BaseIterator &iter, size_t target_sst_size,
                             size_t target_level) {
  // TODO: Lab 4.5 实现从迭代器构造新的 SST

  return {};
}

size_t LSMEngine::get_sst_size(size_t level) {
  if (level == 0) {
    return TomlConfig::getInstance().getLsmPerMemSizeLimit();
  } else {
    return TomlConfig::getInstance().getLsmPerMemSizeLimit() *
           static_cast<size_t>(std::pow(
               TomlConfig::getInstance().getLsmSstLevelRatio(), level));
  }
}


LSM::LSM(std::string path): engine(std::make_shared<LSMEngine>(path)), tran_manager_(std::make_shared<TranManager>(path)) {
  // TODO: Lab 5.5 控制WAL重放与组件的初始化
}

LSM::~LSM() {
  // flush_all();
  tran_manager_->write_tranc_id_file();
}

std::optional<std::string> LSM::get(const std::string &key, bool tranc_off) {
  auto tranc_id = tranc_off ? 0 : tran_manager_->getNextTransactionId();
  auto res = engine->get(key, tranc_id);

  if (res.has_value()) {
    return res.value().first;
  }
  return std::nullopt;
}

std::vector<std::pair<std::string, std::optional<std::string>>>
LSM::get_batch(const std::vector<std::string> &keys) {
  // 1. 获取事务ID
  auto tranc_id = tran_manager_->getNextTransactionId();

  // 2. 调用 engine 的批量查询接口
  auto batch_results = engine->get_batch(keys, tranc_id);

  // 3. 构造最终结果
  std::vector<std::pair<std::string, std::optional<std::string>>> results;
  for (const auto &[key, value] : batch_results) {
    if (value.has_value()) {
      results.emplace_back(key, value->first); // 提取值部分
    } else {
      results.emplace_back(key, std::nullopt); // 键不存在
    }
  }

  return results;
}

void LSM::put(const std::string &key, const std::string &value,
              bool tranc_off) {
  auto tranc_id = tranc_off ? 0 : tran_manager_->getNextTransactionId();
  engine->put(key, value, tranc_id);
}

void LSM::put_batch(
    const std::vector<std::pair<std::string, std::string>> &kvs) {
  auto tranc_id = tran_manager_->getNextTransactionId();
  engine->put_batch(kvs, tranc_id);
}
void LSM::remove(const std::string &key) {
  auto tranc_id = tran_manager_->getNextTransactionId();
  engine->remove(key, tranc_id);
}

void LSM::remove_batch(const std::vector<std::string> &keys) {
  auto tranc_id = tran_manager_->getNextTransactionId();
  engine->remove_batch(keys, tranc_id);
}

void LSM::clear() { engine->clear(); }

void LSM::flush() { auto max_tranc_id = engine->flush(); }

void LSM::flush_all() {
  while (engine->memtable.get_total_size() > 0) {
    auto max_tranc_id = engine->flush();
    tran_manager_->update_max_flushed_tranc_id(max_tranc_id);
  }
}

LSM::LSMIterator LSM::begin(uint64_t tranc_id) {
  return engine->begin(tranc_id);
}

LSM::LSMIterator LSM::end() { return engine->end(); }

std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>>
LSM::lsm_iters_monotony_predicate(
    uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  return engine->lsm_iters_monotony_predicate(tranc_id, predicate);
}

// 开启一个事务
std::shared_ptr<TranContext>
LSM::begin_tran(const IsolationLevel &isolation_level) {
  // TODO: xx
  return {};
}

void LSM::set_log_level(const std::string &level) { reset_log_level(level); }
} // namespace tiny_lsm