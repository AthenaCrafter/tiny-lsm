#pragma once

#include <string>
#include <vector>

// Include the necessary toml11 header
// Assuming a common setup where you include the main header:

namespace tiny_lsm {

class TomlConfig {
 private:
  // --- LSM Core ---
  long long lsm_tol_mem_size_limit_;
  long long lsm_per_mem_size_limit_;
  int lsm_block_size_;
  int lsm_sst_level_ratio_;

  // --- LSM Cache ---
  int lsm_block_cache_capacity_;
  int lsm_block_cache_k_;

  // --- Redis Headers/Separators ---
  std::string redis_expire_header_;
  std::string redis_hash_value_preffix_;
  std::string redis_field_prefix_;
  char redis_field_separator_;
  char redis_list_separator_;
  std::string redis_sorted_set_prefix_;
  int redis_sorted_set_score_len_;
  std::string redis_set_prefix_;

  // --- Bloom Filter ---
  int bloom_filter_expected_size_;
  double bloom_filter_expected_error_rate_;

  // --- WAL ---
  size_t wal_file_size_limit_ = 16;
  size_t wal_buffer_size_ = 16;
  uint64_t wal_clean_interval_ = 1;

 private:
  void setDefaultValues();
  TomlConfig();

  // Method to load configuration from a TOML file
  // Returns true on success, false on failure (e.g., file not found, parse error)
  bool loadFromFile(const std::string& filePath);

 public:
  static const TomlConfig& getInstance();

  long long getLsmPerMemSizeLimit() const;
  long long getLsmTolMemSizeLimit() const;
  int getLsmBlockSize() const;
  int getLsmSstLevelRatio() const;

  int getLsmBlockCacheCapacity() const;
  int getLsmBlockCacheK() const;

  const std::string& getRedisExpireHeader() const;
  const std::string& getRedisHashValuePreffix() const;
  const std::string& getRedisFieldPrefix() const;
  char getRedisFieldSeparator() const;
  char getRedisListSeparator() const;
  const std::string& getRedisSortedSetPrefix() const;
  int getRedisSortedSetScoreLen() const;
  const std::string& getRedisSetPrefix() const;

  int getBloomFilterExpectedSize() const;
  double getBloomFilterExpectedErrorRate() const;

  size_t getWalFileSizeLimit() const;
  size_t getWalBufferSize() const;
  uint64_t getWalCleanInterval() const;
};
}  // namespace tiny_lsm