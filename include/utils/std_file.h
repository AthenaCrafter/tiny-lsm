#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace tiny_lsm {
class StdFile {
 private:
  std::fstream file_;
  std::filesystem::path filename_;

 public:
  StdFile() {}
  ~StdFile() {
    if (file_.is_open()) {
      close();
    }
  }

  bool open(const std::string &filename, bool create);
  bool create(const std::string &filename, std::vector<uint8_t> &buf);
  void close();

  size_t size();

  std::vector<uint8_t> read(size_t offset, size_t length);
  bool write(size_t offset, const void *data, size_t size);
  bool sync();
  bool remove();
};
}  // namespace tiny_lsm