#include "../../include/utils/bloom_filter.h"

#include <cstring>
#include <functional>
#include <iostream>
#include <numeric>
#include <string>

namespace tiny_lsm {

BloomFilter::BloomFilter(){};
BloomFilter::BloomFilter(size_t expected_elements, double false_positive_rate)
    : expected_elements_(expected_elements), false_positive_rate_(false_positive_rate) {
  num_bits_ = (-1) * (expected_elements_ * log(false_positive_rate_)) / (log(2) * log(2));
  num_hashes_ = (num_bits_ / expected_elements_) * log(2);
  bits_.resize(num_bits_);
}

void BloomFilter::add(const std::string &key) {
  for (size_t idx = 0; idx < num_hashes_; ++idx) {
    size_t put_idx = hash(key, idx) % num_bits_;
    size_t put_idx_a = put_idx / 8;
    size_t put_idx_b = (1 << (put_idx % 8));
    bits_[put_idx_a] |= put_idx_b;
  }
}
bool BloomFilter::possibly_contains(const std::string &key) const {
  for (size_t idx = 0; idx < num_hashes_; ++idx) {
    size_t put_idx = hash(key, idx) % num_bits_;
    size_t put_idx_a = put_idx / 8;
    size_t put_idx_b = (1 << (put_idx % 8));
    if ((bits_[put_idx_a] & put_idx_b) == 0) {
      return false;
    }
  }
  return true;
}

void BloomFilter::clear() { bits_.assign(bits_.size(), 0); }

size_t BloomFilter::hash1(const std::string &key) const {
  std::hash<std::string> hasher;
  return hasher(key);
}
size_t BloomFilter::hash2(const std::string &key) const {
  std::hash<std::string> hasher;
  return hasher(key + "salt");
}
size_t BloomFilter::hash(const std::string &key, size_t idx) const {
  size_t key_hash1 = hash1(key);
  size_t key_hash2 = hash2(key);
  return key_hash1 + idx * key_hash2;
}

void BloomFilter::encode(std::vector<uint8_t> &data) {
  data.resize(sizeof(size_t) * 2 + num_bits_);
  void *dst = data.data();
  memcpy(dst, &num_bits_, sizeof(size_t));
  dst += sizeof(size_t);
  memcpy(dst, &num_hashes_, sizeof(size_t));
  dst += sizeof(size_t);
  memcpy(dst, bits_.data(), num_bits_);
  return;
}
std::shared_ptr<BloomFilter> BloomFilter::decode(const std::vector<uint8_t> &data) {
  std::shared_ptr<BloomFilter> bf = std::make_shared<BloomFilter>();

  const void *src = data.data();
  memcpy(&bf->num_bits_, src, sizeof(size_t));
  src += sizeof(size_t);
  memcpy(&bf->num_hashes_, src, sizeof(size_t));
  src += sizeof(size_t);
  bf->bits_.resize(bf->num_bits_);
  memcpy(bf->bits_.data(), src, bf->num_bits_);
  return bf;
}
}  // namespace tiny_lsm