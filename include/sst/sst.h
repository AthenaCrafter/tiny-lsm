#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../block/block.h"
#include "../block/block_cache.h"
#include "../block/blockmeta.h"
#include "../utils/bloom_filter.h"
#include "../utils/files.h"

/**
 * SST
 * ------------------------------------------------------------------------------------------
 * |         Block Section         |          Meta Section         |   Extra Information    |
 * ------------------------------------------------------------------------------------------
 * | data block | ... | data block |            metadata           | meta block offset (32) |
 * ------------------------------------------------------------------------------------------
 *
 * block section - data block
 * ------------------------------------------------------------------------------
 * |        Data Section       |      Offset Section          |     Extra       |
 * ------------------------------------------------------------------------------
 * |Entry#1|Entry#2|...|Entry#N|Offset#1|Offset#2|...|Offset#N| num_of_elements |
 * ------------------------------------------------------------------------------
 * data block - entry
 * ---------------------------------------------------------------
 * |                          Entry                              |
 * ---------------------------------------------------------------
 * |key_len (2B)|key(keylen)|val_len(2B)|val(vallen)|tranc_id(8B)|
 * ---------------------------------------------------------------
 *
 * meta section
 * --------------------------------------------------------------
 * | num_entries (32) | MetaEntry | ... | MetaEntry | Hash (32) |
 * --------------------------------------------------------------
 * meta section - meta entry (block)
 * -------------------------------------------------------------------------------------------------------------
 * | offset (32) | first_key_len (16) | first_key (first_key_len) | last_key_len(16) | last_key
 * (last_key_len) |
 * -------------------------------------------------------------------------------------------------------------
 */

namespace tiny_lsm {

class SstIterator;

class SST : public std::enable_shared_from_this<SST> {
  friend class SSTBuilder;
  friend std::optional<std::pair<SstIterator, SstIterator>> sst_iters_monotony_predicate(
      std::shared_ptr<SST> sst, uint64_t tranc_id,
      std::function<int(const std::string &)> predicate);

 private:
  size_t sst_id;
  FileObj file;
  uint32_t meta_block_offset;
  std::vector<BlockMeta> meta_entries;
  std::string first_key;
  std::string last_key;
  std::shared_ptr<BlockCache> block_cache;
  uint32_t bloom_filter_offset;
  std::shared_ptr<BloomFilter> bloom_filter;
  uint64_t min_tranc_id_ = UINT64_MAX;
  uint64_t max_tranc_id_ = 0;

 public:
  static std::shared_ptr<SST> open(size_t sst_id, FileObj file,
                                   std::shared_ptr<BlockCache> block_cache);
  static void parse_meta_data(std::shared_ptr<SST> sst);
  static void parse_bloom_filter(std::shared_ptr<SST> sst);
  static void parse_tranc_info(std::shared_ptr<SST> sst);
  static std::shared_ptr<SST> create_sst_with_meta_only(size_t sst_id, size_t file_size,
                                                        const std::string &first_key,
                                                        const std::string &last_key,
                                                        std::shared_ptr<BlockCache> block_cache);

  void del_sst();

  std::string get_first_key() const;
  std::string get_last_key() const;

  size_t get_sst_id() const;
  size_t sst_size() const;
  size_t num_blocks() const;

  std::shared_ptr<Block> read_block(size_t block_idx);
  int find_block_idx(const std::string &key);

  SstIterator get(const std::string &key, uint64_t tranc_id);
  SstIterator begin(uint64_t tranc_id);
  SstIterator end();

  std::pair<uint64_t, uint64_t> get_tranc_id_range() const;
};

class SSTBuilder {
 private:
  size_t block_size;
  Block block;
  std::string first_key;
  std::string last_key;
  std::vector<BlockMeta> meta_entries;
  std::vector<uint8_t> data;
  uint32_t meta_data_size_{0};
  std::shared_ptr<BloomFilter> bloom_filter;
  uint64_t min_tranc_id_ = UINT64_MAX;
  uint64_t max_tranc_id_ = 0;

 private:
  void finish_block();

 public:
  SSTBuilder(size_t block_size);
  void add(const std::string &key, const std::string &value, uint64_t tranc_id);
  std::shared_ptr<SST> build(size_t sst_id, const std::string &path,
                             std::shared_ptr<BlockCache> block_cache);
  void clear();
  size_t estimated_size() const;
};
}  // namespace tiny_lsm