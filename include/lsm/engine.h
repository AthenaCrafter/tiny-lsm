#pragma once

#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../memtable/memtable.h"
#include "../sst/sst.h"
#include "compact.h"
#include "transaction.h"
#include "two_merge_iterator.h"

namespace tiny_lsm {

class LevelIterator;

class LSMEngine : public std::enable_shared_from_this<LSMEngine> {
 public:
  std::string data_dir_;

  MemTable memtable;

  std::shared_mutex ssts_mtx;
  std::unordered_map<size_t, std::shared_ptr<SST>> ssts;
  std::map<size_t, std::deque<size_t>> level_sst_ids;

  size_t next_sst_id = 0;
  size_t cur_max_level = 0;

  std::shared_ptr<BlockCache> block_cache;

 public:
  LSMEngine(const std::string &data_dir);
  ~LSMEngine();

  std::optional<std::pair<std::string, uint64_t>> get_val_from_sst_(std::shared_ptr<SST> sst_ptr,
                                                                    const std::string &target_key,
                                                                    uint64_t tranc_id);
  std::optional<std::pair<std::string, uint64_t>> sst_get_(const std::string &key,
                                                           uint64_t tranc_id);
  std::optional<std::pair<std::string, uint64_t>> get(const std::string &key, uint64_t tranc_id);
  std::vector<std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>> get_batch(
      const std::vector<std::string> &keys, uint64_t tranc_id);

  std::string get_sst_path(size_t sst_id, size_t target_level);
  uint64_t flush();

  uint64_t put(const std::string &key, const std::string &value, uint64_t tranc_id);
  uint64_t put_batch(const std::vector<std::pair<std::string, std::string>> &kvs,
                     uint64_t tranc_id);

  uint64_t remove(const std::string &key, uint64_t tranc_id);
  uint64_t remove_batch(const std::vector<std::string> &keys, uint64_t tranc_id);

  void clear();

  std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>> lsm_iters_monotony_predicate(
      uint64_t tranc_id, std::function<int(const std::string &)> predicate);

  LevelIterator begin(uint64_t tranc_id);
  LevelIterator end();

  static size_t get_sst_size(size_t level);

 private:
  void get_sst_id_level(std::string path, size_t &sst_id, size_t &target_level);

  std::vector<std::shared_ptr<SST>> full_l0_l1_compact(std::vector<size_t> &l0_ids,
                                                       std::vector<size_t> &l1_ids);
  std::vector<std::shared_ptr<SST>> full_common_compact(std::vector<size_t> &lx_ids,
                                                        std::vector<size_t> &ly_ids,
                                                        size_t level_y);
  void full_compact(size_t src_level);

  std::vector<std::shared_ptr<SST>> gen_sst_from_iter(TwoMergeIterator &iter,
                                                      size_t target_sst_size, size_t target_level);
};

class LSM {
 private:
  std::string data_dir_;
  std::shared_ptr<LSMEngine> engine_;
  std::shared_ptr<TranManager> tranc_manager_;
  std::shared_ptr<WAL> wal_;

 public:
  LSM(const std::string &data_dir);
  ~LSM();

  void recover_from_wal();
  void init_new_wal();

  std::optional<std::string> get(const std::string &key, bool tranc_off = false);
  std::vector<std::pair<std::string, std::optional<std::string>>> get_batch(
      const std::vector<std::string> &keys);

  void put(const std::string &key, const std::string &value, bool tranc_off = false);
  void put_batch(const std::vector<std::pair<std::string, std::string>> &kvs);

  void remove(const std::string &key);
  void remove_batch(const std::vector<std::string> &keys);

  using LSMIterator = LevelIterator;
  LSMIterator begin(uint64_t tranc_id);
  LSMIterator end();

  std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>> lsm_iters_monotony_predicate(
      uint64_t tranc_id, std::function<int(const std::string &)> predicate);

  void clear();
  void flush();
  void flush_all();

  std::shared_ptr<TranContext> begin_tran(const IsolationLevel &isolation_level);

  void set_log_level(const std::string &level);
};
}  // namespace tiny_lsm