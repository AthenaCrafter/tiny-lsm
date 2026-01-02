#include "../../include/lsm/engine.h"
#include "../../include/lsm/transaction.h"
#include "../../include/utils/files.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace tiny_lsm {

inline std::string isolation_level_to_string(const IsolationLevel &level) {
  switch (level) {
  case IsolationLevel::READ_UNCOMMITTED:
    return "READ_UNCOMMITTED";
  case IsolationLevel::READ_COMMITTED:
    return "READ_COMMITTED";
  case IsolationLevel::REPEATABLE_READ:
    return "REPEATABLE_READ";
  case IsolationLevel::SERIALIZABLE:
    return "SERIALIZABLE";
  default:
    return "UNKNOWN";
  }
}

TranContext::TranContext(uint64_t tranc_id, std::shared_ptr<LSMEngine> engine, std::shared_ptr<TranManager> tranManager, const enum IsolationLevel &isolation_level) {
  tranc_id_ = tranc_id;
  isolation_level_ = isolation_level;
  engine_ = engine;
  tranManager_ = tranManager;
  snap_tranc_id_ = tranManager_->get_max_finished_tranc_id_();
  operations.push_back(Record::createRecord(tranc_id_));
}

void TranContext::put(const std::string &key, const std::string &value) {
  operations.push_back(Record::putRecord(tranc_id_, key, value));
  if(isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    auto pre_record = engine_->get(key, 0);
    // TODO: if another transaction commit between get and put, then rollback would skip this transaction
    rollback_map_[key] = pre_record;
    engine_->put(key, value, tranc_id_);
  } else {
    temp_map_[key] = value;
  }
}
void TranContext::remove(const std::string &key) {
  operations.push_back(Record::deleteRecord(tranc_id_, key));
  if(isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    auto pre_record = engine_->get(key, 0);
    rollback_map_[key] = pre_record;
    engine_->put(key, "", tranc_id_);
  } else {
    temp_map_[key] = "";
  }
}
std::optional<std::string> TranContext::get(const std::string &key) {
  std::optional<std::pair<std::string, uint64_t>> query;
  if(isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    query = engine_->get(key, 0);
  } else {
    // If has written before, return write value instead
    if(temp_map_.find(key) != temp_map_.end()) {
      return std::make_optional(temp_map_[key]);
    }
    
    if(isolation_level_ == IsolationLevel::READ_COMMITTED) {
      query = engine_->get(key, tranManager_->get_max_finished_tranc_id_());
    } else {  // REPEATABLE_READ snap data, each invoke has same result
      if(read_map_.find(key) != read_map_.end()) {
        query = read_map_[key];
      } else {
        query = engine_->get(key, snap_tranc_id_);
        read_map_[key] = query;
      }
    }
  }

  return query.has_value()? std::make_optional(query.value().first) : std::nullopt;
}

bool TranContext::commit(bool test_fail) {
  if(isAborted || isCommited) {
    return false;
  }

  if(isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    if(!tranManager_->write_to_wal(operations)) {
      throw std::runtime_error("transaction commit wal error!");
    }
    tranManager_->update_max_finished_tranc_id(tranc_id_);
    isCommited = true;
    // tranManager_->activeTrans_.erase(tranc_id_);
    return true;
  }

  // TODO: conflict check only for REPEATABLE_READ or SERIALIZABLE?
  // Serialize commit: use memtable cur_lock & frozen_lock, not commit_lock: avoid READ_UNCOMMITED PUT
  std::unique_lock<std::shared_mutex> cur_lock(engine_->memtable.cur_mtx_);
  std::unique_lock<std::shared_mutex> frozen_lock(engine_->memtable.frozen_mtx_);
  // Why lock sst: avoid READ_UNCOMMITED PUT who finishes and unlocks memtable but needs to compact sst
  std::shared_lock<std::shared_mutex> sst_lock(engine_->ssts_mtx);
  for(auto &[key, value] : temp_map_) {
    auto memtable_result = engine_->memtable.get_(key, 0);
    if(memtable_result.is_valid()) {
      if(memtable_result.get_tranc_id() > tranc_id_) {
        isAborted = true;
        return false;
      }
      continue;
    }
    
    // no flushed transaction larger than tranc_id_, there can't be any new data in ssts 
    if(tranManager_->get_max_flushed_tranc_id() < tranc_id_) {
      continue;
    }

    // find data whose tranc_id larger than tranc_id_ in sst
    sst_result = engine_->sst_get_(key, 0);
    if(sst_result.has_value() && sst_result.value().second > tranc_id_) {
      isAborted = true;
      return false;
    }
  }

  // WAL before write
  operations.push_back(Record::commitRecord(tranc_id_));
  if(!tranManager_->write_to_wal(operations)) {
    throw std::runtime_error("transaction commit wal error!");
  }

  // write
  for(auto &[key, value] : temp_map_) {
    engine_->memtable.put_(key, value, tranc_id_);
  }

  cur_lock.unlock();
  frozen_lock.unlock();
  sst_lock.unlock();

  tranManager_->update_max_finished_tranc_id(tranc_id_);
  isCommited = true;
  // tranManager_->activeTrans_.erase(tranc_id_);
  return true;
}
bool TranContext::abort() {
  if(isAborted || isCommited) {
    return false;
  }

  operations.push_back(Record::rollbackRecord(tranc_id_));

  if(isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    for(auto &[key, pre_state] : rollback_map_) {

    }
  } else {
    temp_map_.clear();
  }

  tranManager_->update_max_finished_tranc_id(tranc_id_);
  isAborted = true;
  // tranManager_->activeTrans_.erase(tranc_id_);
  return true;
}

enum IsolationLevel TranContext::get_isolation_level() {
  return isolation_level_;
}

TranManager::TranManager(std::string data_dir) : data_dir_(data_dir) {
  auto tranc_file_path = get_tranc_id_file_path();
  if(std::filesystem::exists(tranc_file_path)) {
    tranc_id_file_ = FileObj::open(tranc_file_path, false);
    read_tranc_id_file();
  }
}
TranManager::~TranManager() { write_tranc_id_file(); }

void TranManager::init_new_wal() {
  // TODO: Lab 5.x 初始化 wal
}

void TranManager::set_engine(std::shared_ptr<LSMEngine> engine) {
  engine_ = std::move(engine);
}

void TranManager::read_tranc_id_file() {
  nextTransactionId_ = tranc_id_file_.read_uint64(0);
  max_finished_tranc_id_ = tranc_id_file_.read_uint64(sizeof(uint64_t));
  max_flushed_tranc_id_ = tranc_id_file_.read_uint64(2*sizeof(uint64_t));
}
void TranManager::write_tranc_id_file() {
  uint64_t tmp;
  std::vector<uint8_t> data;

  data.resize(3*sizeof(uint64_t));
  void* dst = data.data();

  tmp = nextTransactionId_.load();
  memcpy(dst, &tmp, sizeof(uint64_t));
  dst += sizeof(uint64_t);

  tmp = max_finished_tranc_id_.load();
  memcpy(dst, &tmp, sizeof(uint64_t));
  dst += sizeof(uint64_t);

  tmp = max_flushed_tranc_id_.load();
  memcpy(dst, &tmp, sizeof(uint64_t));

  tranc_id_file_.write(0, data);
}

void TranManager::update_max_finished_tranc_id(uint64_t tranc_id) {
  if(max_finished_tranc_id_.load() < tranc_id) {
    max_finished_tranc_id_.store(tranc_id);
  }
}
void TranManager::update_max_flushed_tranc_id(uint64_t tranc_id) {
  if(max_flushed_tranc_id_.load() < tranc_id) {
    max_flushed_tranc_id_.store(tranc_id);
  }
}

uint64_t TranManager::getNextTransactionId() {
  return nextTransactionId_.fetch_add(1, std::memory_order_relaxed);
}
uint64_t TranManager::get_max_flushed_tranc_id() {
  return max_flushed_tranc_id_.load();
}
uint64_t TranManager::get_max_finished_tranc_id_() {
  return max_finished_tranc_id_.load();
}

std::shared_ptr<TranContext> TranManager::new_tranc(const IsolationLevel &isolation_level) {
  auto new_tranc_id = getNextTransactionId();
  auto tran_manager_ = shared_from_this();
  std::shared_ptr<TranContext> new_tranc_ptr = std::make_shared<TranContext>(new_tranc_id, engine_, tran_manager_, isolation_level);
  activeTrans_[new_tranc_id] = new_tranc_ptr;
  return new_tranc_ptr;
}
std::string TranManager::get_tranc_id_file_path() {
  if (data_dir_.empty()) {
    data_dir_ = "./";
  }
  return data_dir_ + "/tranc_id";
}

std::map<uint64_t, std::vector<Record>> TranManager::check_recover() {
  // TODO: Lab 5.5
  return {};
}

bool TranManager::write_to_wal(const std::vector<Record> &records) {
  try {
    wal_->log(records, true);
  } catch(const std::exception &e) {
    return false;
  }
  return true;
}

// void TranManager::flusher() {
//   while (flush_thread_running_.load()) {
//     std::this_thread::sleep_for(std::chrono::seconds(1));
//     write_tranc_id_file();
//   }
// }

} // namespace tiny_lsm