#include "../../include/sst/sst.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <stdexcept>

#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/sst/sst_iterator.h"

namespace tiny_lsm {

std::shared_ptr<SST> SST::open(size_t sst_id, FileObj file,
                               std::shared_ptr<BlockCache> block_cache) {
  auto sst = std::make_shared<SST>();

  sst->sst_id = sst_id;
  sst->file = std::move(file);
  sst->block_cache = block_cache;

  // get sst tranc info
  parse_tranc_info(sst);

  // get sst bloom filter
  parse_bloom_filter(sst);

  // get sst metadata
  parse_meta_data(sst);

  // get sst first&last key
  size_t meta_entries_num = sst->meta_entries.size();
  if (meta_entries_num == 0) {
    std::runtime_error("fail to parse sst meta data");
  }
  sst->first_key = sst->meta_entries[0].first_key_;
  sst->last_key = sst->meta_entries[meta_entries_num - 1].last_key_;

  return sst;
}
void SST::parse_tranc_info(std::shared_ptr<SST> sst) {
  std::vector<uint8_t> max_tranc_offset_data =
      sst->file.read_to_slice(sst->file.size() - sizeof(uint64_t), sizeof(uint64_t));
  memcpy(&sst->max_tranc_id_, max_tranc_offset_data.data(), sizeof(uint64_t));

  std::vector<uint8_t> min_tranc_offset_data =
      sst->file.read_to_slice(sst->file.size() - sizeof(uint64_t) * 2, sizeof(uint64_t));
  memcpy(&sst->min_tranc_id_, min_tranc_offset_data.data(), sizeof(uint64_t));
}
void SST::parse_bloom_filter(std::shared_ptr<SST> sst) {
  // get bloom filter data offset
  std::vector<uint8_t> bloom_filter_offset_data = sst->file.read_to_slice(
      sst->file.size() - sizeof(uint64_t) * 2 - sizeof(uint32_t), sizeof(uint32_t));
  memcpy(&sst->bloom_filter_offset, bloom_filter_offset_data.data(), sizeof(uint32_t));

  // get bloom filter data
  std::vector<uint8_t> bloom_filter_data = sst->file.read_to_slice(
      sst->bloom_filter_offset,
      sst->file.size() - sizeof(uint64_t) * 2 - sizeof(uint32_t) * 2 - sst->bloom_filter_offset);

  // get bloom filter
  sst->bloom_filter = BloomFilter::decode(bloom_filter_data);
}
void SST::parse_meta_data(std::shared_ptr<SST> sst) {
  // get meta data offset
  std::vector<uint8_t> metaoffset_data = sst->file.read_to_slice(
      sst->file.size() - sizeof(uint64_t) * 2 - sizeof(uint32_t) * 2, sizeof(uint32_t));
  memcpy(&sst->meta_block_offset, metaoffset_data.data(), sizeof(uint32_t));

  // get meta data
  std::vector<uint8_t> meta_data = sst->file.read_to_slice(
      sst->meta_block_offset, sst->bloom_filter_offset - sst->meta_block_offset);

  // get meta entries
  sst->meta_entries = BlockMeta::decode_meta_from_slice(meta_data);
}

std::shared_ptr<SST> SST::create_sst_with_meta_only(size_t sst_id, size_t file_size,
                                                    const std::string &first_key,
                                                    const std::string &last_key,
                                                    std::shared_ptr<BlockCache> block_cache) {
  auto sst = std::make_shared<SST>();

  sst->sst_id = sst_id;
  sst->file.set_size(file_size);
  sst->first_key = first_key;
  sst->last_key = last_key;
  sst->meta_block_offset = 0;
  sst->block_cache = block_cache;
  sst->bloom_filter =
      std::make_shared<BloomFilter>(TomlConfig::getInstance().getBloomFilterExpectedSize(),
                                    TomlConfig::getInstance().getBloomFilterExpectedErrorRate());
  return sst;
}

void SST::del_sst() { file.del_file(); }

std::string SST::get_first_key() const { return first_key; }
std::string SST::get_last_key() const { return last_key; }

size_t SST::get_sst_id() const { return sst_id; }
size_t SST::sst_size() const { return file.size(); }
size_t SST::num_blocks() const { return meta_entries.size(); }

std::shared_ptr<Block> SST::read_block(size_t block_idx) {
  if (block_idx < 0 || block_idx >= num_blocks()) {
    return nullptr;
  }

  std::shared_ptr<Block> block_ptr;

  // find whether block cache has destinated block
  block_ptr = block_cache->get(sst_id, block_idx);
  if (block_ptr) {
    return block_ptr;
  }

  // get block meta data from metadata
  BlockMeta blockmeta = meta_entries[block_idx];

  // get start and end offset of target block in block data ([start_offset, end_offset))
  uint32_t start_offset = blockmeta.offset_;
  uint32_t end_offset = block_idx == meta_entries.size() - 1 ? meta_block_offset
                                                             : meta_entries[block_idx + 1].offset_;
  std::vector<uint8_t> block_data =
      std::move(file.read_to_slice(start_offset, end_offset - start_offset));

  // decode vector<uint8_t> to get block object
  block_ptr = Block::decode(block_data, false);
  block_cache->put(sst_id, block_idx, block_ptr);
  return block_ptr;
}
int SST::find_block_idx(const std::string &key) {
  if (!bloom_filter->possibly_contains(key)) {
    return -1;
  }
  int l = 0, r = meta_entries.size() - 1, mid;
  while (l <= r) {
    mid = (l + r) >> 1;
    auto block_first_key = meta_entries[mid].first_key_;
    auto block_last_key = meta_entries[mid].last_key_;
    if (key.size() < block_first_key.size() ||
        (key.size() == block_first_key.size() && key < block_first_key)) {
      r = mid - 1;
    } else if (key.size() > block_last_key.size() ||
               (key.size() == block_last_key.size() && key > block_last_key)) {
      l = mid + 1;
    } else {
      return mid;
    }
  }
  return -1;
}

SstIterator SST::get(const std::string &key, uint64_t tranc_id) {
  std::shared_ptr<SST> sst_ptr = shared_from_this();
  SstIterator sst_iter = SstIterator(sst_ptr, key, tranc_id);
  if (!sst_iter.is_valid()) {
    throw std::runtime_error("Not implemented");
  }
  return sst_iter;
}
SstIterator SST::begin(uint64_t tranc_id) {
  std::shared_ptr<SST> sst_ptr = shared_from_this();
  return SstIterator(sst_ptr, tranc_id);
}
SstIterator SST::end() { return SstIterator(nullptr, 0); }

std::pair<uint64_t, uint64_t> SST::get_tranc_id_range() const {
  return std::make_pair(min_tranc_id_, max_tranc_id_);
}

SSTBuilder::SSTBuilder(size_t block_size) : block(block_size) {
  bloom_filter =
      std::make_shared<BloomFilter>(TomlConfig::getInstance().getBloomFilterExpectedSize(),
                                    TomlConfig::getInstance().getBloomFilterExpectedErrorRate());
  block.set_capacity(block_size);
  block.clear();
  clear();
}

void SSTBuilder::add(const std::string &key, const std::string &value, uint64_t tranc_id) {
  if (key == "" || value == "") {
    std::runtime_error("key or value is empty");
  }

  if (first_key == "") {
    first_key = key;
  }

  bool res = block.add_entry(key, value, tranc_id, false);
  if (!res) {
    finish_block();
    block.add_entry(key, value, tranc_id, false);
  }
  bloom_filter->add(key);

  if (min_tranc_id_ > tranc_id) {
    min_tranc_id_ = tranc_id;
  }
  if (max_tranc_id_ < tranc_id) {
    max_tranc_id_ = tranc_id;
  }
  last_key = key;
}

void SSTBuilder::finish_block() {
  size_t block_offset = data.size();

  // block data
  std::vector<uint8_t> encoded = block.encode();
  if (encoded.size() <= sizeof(uint16_t)) {
    throw std::runtime_error("no block entry");
  }
  data.reserve(data.size() + encoded.size());
  data.insert(data.end(), encoded.cbegin(), encoded.cend());

  // block metadata
  std::string block_first_key = block.get_first_key();
  meta_entries.push_back(BlockMeta(block_offset, block_first_key, last_key));

  meta_data_size_ += block_first_key.size() + last_key.size() + 4 + 2 + 2;
  // prepare for new block
  block.clear();
}

std::shared_ptr<SST> SSTBuilder::build(size_t sst_id, const std::string &path,
                                       std::shared_ptr<BlockCache> block_cache) {
  finish_block();

  std::shared_ptr<SST> sst_ptr = std::make_shared<SST>();

  // get meta data offset
  uint32_t meta_offset = data.size();
  // all meta data
  std::vector<uint8_t> meta_data;
  BlockMeta::encode_meta_to_slice(meta_entries, meta_data);
  data.reserve(data.size() + meta_data.size());
  data.insert(data.end(), meta_data.cbegin(), meta_data.cend());

  // get bloom filter data offset
  uint32_t bloom_filter_offset = data.size();
  // bloom filter data
  std::vector<uint8_t> bloom_filter_data;
  bloom_filter->encode(bloom_filter_data);
  data.reserve(data.size() + bloom_filter_data.size());
  data.insert(data.end(), bloom_filter_data.cbegin(), bloom_filter_data.cend());

  // set bloom filter data
  size_t pre_len = data.size();
  data.resize(data.size() + sizeof(uint32_t));
  void *dst = data.data() + pre_len;
  memcpy(dst, &bloom_filter_offset, sizeof(uint32_t));

  // set meta offset
  pre_len = data.size();
  data.resize(data.size() + sizeof(uint32_t));
  dst = data.data() + pre_len;
  memcpy(dst, &meta_offset, sizeof(uint32_t));

  // set bloom offset
  pre_len = data.size();
  data.resize(data.size() + sizeof(uint32_t));
  dst = data.data() + pre_len;
  memcpy(dst, &bloom_filter_offset, sizeof(uint32_t));

  // set min tranc id
  pre_len = data.size();
  data.resize(data.size() + sizeof(uint64_t));
  dst = data.data() + pre_len;
  memcpy(dst, &min_tranc_id_, sizeof(uint64_t));

  // set max tranc id
  pre_len = data.size();
  data.resize(data.size() + sizeof(uint64_t));
  dst = data.data() + pre_len;
  memcpy(dst, &max_tranc_id_, sizeof(uint64_t));

  // sst fields
  sst_ptr->sst_id = sst_id;
  sst_ptr->file = FileObj::create_and_write(path, data);
  sst_ptr->meta_entries = meta_entries;
  sst_ptr->meta_block_offset = meta_offset;
  sst_ptr->first_key = first_key;
  sst_ptr->last_key = last_key;
  sst_ptr->min_tranc_id_ = min_tranc_id_;
  sst_ptr->max_tranc_id_ = max_tranc_id_;
  sst_ptr->block_cache = block_cache;
  sst_ptr->bloom_filter = bloom_filter;

  // clear all data
  clear();

  return sst_ptr;
}

void SSTBuilder::clear() {
  data.clear();
  meta_entries.clear();
  first_key.clear();
  last_key.clear();
  min_tranc_id_ = UINT64_MAX;
  max_tranc_id_ = 0;
}

size_t SSTBuilder::estimated_size() const { return data.size() + meta_data_size_ + 4; }
}  // namespace tiny_lsm