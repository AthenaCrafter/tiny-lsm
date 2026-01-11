#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tiny_lsm {

class BloomFilter {
 public:
  BloomFilter();
  BloomFilter(size_t expected_elements, double false_positive_rate);

  void add(const std::string &key);
  bool possibly_contains(const std::string &key) const;

  void clear();

  void encode(std::vector<uint8_t> &data);
  static std::shared_ptr<BloomFilter> decode(const std::vector<uint8_t> &data);

 private:
  size_t expected_elements_;    // n
  double false_positive_rate_;  // p
  size_t num_hashes_;           // k
  size_t num_bits_;             // m
  std::vector<uint8_t> bits_;

 private:
  size_t hash1(const std::string &key) const;
  size_t hash2(const std::string &key) const;
  size_t hash(const std::string &key, size_t idx) const;
};
}  // namespace tiny_lsm