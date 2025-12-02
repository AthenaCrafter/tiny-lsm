#pragma once

#include "mmap_file.h"
#include "std_file.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tiny_lsm {

class FileObj {
private:
  std::unique_ptr<StdFile> m_file;
  size_t m_size;

public:
  FileObj();
  ~FileObj();

  // 禁用拷贝
  FileObj(const FileObj &) = delete;
  FileObj &operator=(const FileObj &) = delete;

  // 实现移动语义
  FileObj(FileObj &&other) noexcept;
  FileObj &operator=(FileObj &&other) noexcept;

  size_t size() const;
  void set_size(size_t size);

  void del_file();

  static FileObj open(const std::string &path, bool create);
  
  std::vector<uint8_t> read_to_slice(size_t offset, size_t length);
  uint8_t read_uint8(size_t offset);
  uint16_t read_uint16(size_t offset);
  uint32_t read_uint32(size_t offset);
  uint64_t read_uint64(size_t offset);

  static FileObj create_and_write(const std::string &path, std::vector<uint8_t> buf);
  bool write(size_t offset, std::vector<uint8_t> &buf);
  bool append(std::vector<uint8_t> &buf);

  bool sync();
};
} // namespace tiny_lsm