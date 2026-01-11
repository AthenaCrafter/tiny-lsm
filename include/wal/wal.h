#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../utils/files.h"
#include "record.h"

namespace tiny_lsm {

class WAL {
 public:
  WAL(const std::string &data_dir, size_t buffer_size, uint64_t checkpoint, uint64_t clean_interval,
      uint64_t file_size_limit);
  ~WAL();

  static std::map<uint64_t, std::vector<Record>> recover(const std::string &log_dir,
                                                         uint64_t max_finished_tranc_id);

  bool log(const std::vector<Record> &records, bool force_flush = false);
  void flush();

  void set_checkpoint(uint64_t checkpoint);

 private:
  void cleaner();
  void clean_wal_file();

 protected:
  std::string wal_prefix_;
  uint32_t active_wal_id_{0};
  std::string active_wal_path_;
  FileObj active_wal_file_;
  size_t file_size_limit_;

  std::mutex mutex_;
  size_t buffer_size_;
  std::vector<Record> log_buffer_;

  std::thread cleaner_thread_;
  uint64_t clean_tranc_id_checkpoint_;
  uint64_t clean_interval_;
  bool clean_stopped_{false};
};
}  // namespace tiny_lsm