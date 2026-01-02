// src/wal/wal.cpp

#include "../../include/wal/wal.h"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <vector>

namespace tiny_lsm {

WAL::WAL(const std::string &log_dir, size_t buffer_size,
         uint64_t max_finished_tranc_id, uint64_t clean_interval,
         uint64_t file_size_limit) {
  buffer_size_ = buffer_size;
  max_finished_tranc_id_ = max_finished_tranc_id;
  clean_interval_ = clean_interval;
  file_size_limit_ = file_size_limit;

  if (log_dir.empty()) {
    log_dir = "./";
  }
  active_log_path_ = log_dir + "/tranc_id";
  log_file_ = FileObj::create_and_write(active_log_path_, std::vector<uint8_t>());
}

WAL::~WAL() {
  // TODO Lab 5.4 : 实现WAL的清理流程
}

std::map<uint64_t, std::vector<Record>> WAL::recover(const std::string &log_dir, uint64_t max_flushed_tranc_id) {
  // TODO: Lab 5.5 检查需要重放的WAL日志
  return {};
}

void WAL::log(const std::vector<Record> &records, bool force_flush) {
  std::unique_lock<std::mutex> lg(mutex_);

  // put record to log_buffer_
  for(auto &record : records) {
    log_buffer_.push_back(std::move(record));
  }

  // if buffer size up to limit, flush to disk
  if(log_buffer_.size() < buffer_size_ && !force_flush) {
    return;
  }

  std::vector<uint8_t> data; 
  for(auto &record : log_buffer_) {
    auto record_data = record.encode();
    data.insert(data.end(). record_data.begin(), record_data.end());
  }
  if(!log_file_.append(data)) {
    throw std::runtime_error("WAL flush error!");
  }
  log_buffer_.clear();
}

void WAL::flush() {
}

void WAL::cleaner() {
  // TODO Lab 5.4 : 实现WAL的清理线程
}

} // namespace tiny_lsm