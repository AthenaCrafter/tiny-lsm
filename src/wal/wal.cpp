#include "../../include/wal/wal.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

#include "utils/files.h"

namespace tiny_lsm {

WAL::WAL(const std::string &data_dir, size_t buffer_size, uint64_t checkpoint,
         uint64_t clean_interval, uint64_t file_size_limit) {
  file_size_limit_ = file_size_limit;
  buffer_size_ = buffer_size;
  clean_interval_ = clean_interval;
  clean_tranc_id_checkpoint_ = checkpoint;

  wal_prefix_ = data_dir + "/wal_";

  std::stringstream ss;
  ss << wal_prefix_ << active_wal_id_;
  active_wal_path_ = ss.str();
  active_wal_file_ = FileObj::open(active_wal_path_, true);

  cleaner_thread_ = std::thread(&WAL::cleaner, this);
}
WAL::~WAL() {
  // flush records left in buffer
  log({}, true);

  clean_stopped_ = true;

  if (cleaner_thread_.joinable()) {
    cleaner_thread_.join();
  }
}

std::map<uint64_t, std::vector<Record>> WAL::recover(const std::string &data_dir,
                                                     uint64_t max_flushed_tranc_id) {
  std::map<uint64_t, std::vector<Record>> undo_tranc_records;

  // get all wal file path
  std::vector<std::string> wal_file_paths;
  for (const auto &entry : std::filesystem::directory_iterator(data_dir)) {
    if (entry.is_regular_file()) {
      std::string filename = entry.path().filename().string();
      if (filename.find("wal") != std::string::npos) {
        wal_file_paths.push_back(data_dir + filename);
      }
    }
  }

  std::sort(wal_file_paths.begin(), wal_file_paths.end(),
            [](const std::string &a, const std::string &b) {
              if (a.size() != b.size()) {
                return a.size() < b.size();
              }
              return a < b;
            });

  FileObj wal_file;
  std::vector<uint8_t> wal_data;
  std::vector<Record> wal_records;
  for (auto &wal_path : wal_file_paths) {
    wal_file = FileObj::open(wal_path, false);
    wal_data = wal_file.read_to_slice(0, wal_file.size());
    wal_records = Record::decode(std::move(wal_data));
    for (const auto &record : wal_records) {
      // TODO max_flushed_tranc_id's data not all flushed to sst
      if (record.getTrancId() <= max_flushed_tranc_id) {
        continue;
      }
      if (record.getOperationType() == OperationType::CREATE) {
        undo_tranc_records[record.getTrancId()] = std::vector<Record>{};
      } else if (record.getOperationType() == OperationType::PUT ||
                 record.getOperationType() == OperationType::DELETE) {
        undo_tranc_records[record.getTrancId()].push_back(record);
      }
    }
  }

  return undo_tranc_records;
}

bool WAL::log(const std::vector<Record> &records, bool force_flush) {
  std::unique_lock<std::mutex> lg(mutex_);

  // put record to log_buffer_
  for (auto &record : records) {
    log_buffer_.push_back(std::move(record));
  }

  // if buffer size up to limit, flush to disk
  if (log_buffer_.size() < buffer_size_ && !force_flush) {
    return true;
  }

  std::vector<uint8_t> data;
  for (auto &record : log_buffer_) {
    auto record_data = record.encode();
    data.insert(data.end(), record_data.begin(), record_data.end());
  }
  if (!active_wal_file_.append(data)) {
    std::cout << "WAL flush write error!" << std::endl;
    return false;
  }
  if (!active_wal_file_.sync()) {
    std::cout << "WAL flush sync error!" << std::endl;
    return false;
  }

  log_buffer_.clear();

  // reset file if file size up to limit
  if (active_wal_file_.size() >= file_size_limit_) {
    active_wal_id_++;
    std::stringstream ss;
    ss << wal_prefix_ << active_wal_id_;
    active_wal_path_ = ss.str();
    active_wal_file_ = FileObj::open(active_wal_path_, true);
  }
  return true;
}
void WAL::flush() {}

void WAL::set_checkpoint(uint64_t checkpoint) { clean_tranc_id_checkpoint_ = checkpoint; }
void WAL::cleaner() {
  while (!clean_stopped_) {
    std::this_thread::sleep_for(std::chrono::seconds(clean_interval_));
    // when thread woken after sleep/wait, it needs to check quit condition again
    if (clean_stopped_) {
      break;
    }
    clean_wal_file();
  }
}
void WAL::clean_wal_file() {
  uint32_t snap_wal_idx = active_wal_id_;
  uint64_t snap_checkpoint = clean_tranc_id_checkpoint_;

  std::string cur_wal_path = "";
  FileObj cur_wal_file;

  std::vector<uint8_t> record_data;
  std::vector<Record> records;
  bool has_unfinshed = false;
  std::vector<std::string> del_wal_path_ls;

  for (uint32_t cur_wal_idx = 0; cur_wal_idx < snap_wal_idx; ++cur_wal_idx) {
    std::stringstream ss;
    ss << wal_prefix_ << cur_wal_idx;
    cur_wal_path = ss.str();
    cur_wal_file = FileObj::open(cur_wal_path, true);

    record_data = cur_wal_file.read_to_slice(0, cur_wal_file.size());
    records = Record::decode(std::move(record_data));

    has_unfinshed = false;
    for (auto &record : records) {
      if (record.getTrancId() > snap_checkpoint) {
        has_unfinshed = true;
        break;
      }
    }

    if (!has_unfinshed) {
      del_wal_path_ls.push_back(cur_wal_path);
    }
  }

  for (auto &del_wal_path : del_wal_path_ls) {
    try {
      std::filesystem::remove(del_wal_path);
      std::cout << "WAL clean wal file " << del_wal_path << std::endl;
    } catch (const std::exception &e) {
      std::cout << "WAL clean wal file " << del_wal_path << " failed" << std::endl;
    }
  }
}

}  // namespace tiny_lsm