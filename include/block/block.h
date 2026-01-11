#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tiny_lsm {

class BlockIterator;

class Block : public std::enable_shared_from_this<Block> {
  friend BlockIterator;

 private:
  std::vector<uint8_t> data_;
  std::vector<uint16_t> offsets_;
  size_t capacity_;
  uint16_t last_entry_len_ = 0;
  static constexpr uint16_t basic_entry_len_ =
      sizeof(uint16_t) + sizeof(uint16_t) + sizeof(uint64_t);  // key_len + value_len + tranc_id_len

 private:
  struct Entry {
    std::string key;
    std::string value;
    uint64_t tranc_id;
  };

  std::string get_key_at(size_t offset) const;
  std::string get_value_at(size_t offset) const;
  uint64_t get_tranc_id_at(size_t offset) const;
  Entry get_entry_at(size_t offset) const;

  bool is_same_key(size_t idx, const std::string &target_key) const;
  int compare_key_at(size_t offset, const std::string &target) const;

  int adjust_idx_by_tranc_id(size_t idx, uint64_t tranc_id);

 public:
  Block() = default;
  Block(size_t capacity);

  void clear();
  void set_capacity(size_t capacity);

  bool add_entry(const std::string &key, const std::string &value, uint64_t tranc_id,
                 bool force_write);
  std::vector<uint8_t> encode();
  static std::shared_ptr<Block> decode(const std::vector<uint8_t> &encoded, bool with_hash = false);

  std::string get_first_key();
  size_t get_offset_at(size_t idx) const;
  std::optional<size_t> get_idx_binary(const std::string &key, uint64_t tranc_id);
  std::optional<std::string> get_value_binary(const std::string &key, uint64_t tranc_id);
  std::optional<std::pair<std::string, uint64_t>> get_value_tranc_binary(const std::string &key,
                                                                         uint64_t tranc_id);

  bool is_empty() const;
  size_t size() const;
  size_t cur_size() const;

  std::optional<std::pair<std::shared_ptr<BlockIterator>, std::shared_ptr<BlockIterator>>>
  iters_preffix(uint64_t tranc_id, const std::string &preffix);
  std::optional<std::pair<std::shared_ptr<BlockIterator>, std::shared_ptr<BlockIterator>>>
  get_monotony_predicate_iters(uint64_t tranc_id, std::function<int(const std::string &)> func);

  BlockIterator begin(uint64_t tranc_id = 0);
  BlockIterator end();
};
}  // namespace tiny_lsm
