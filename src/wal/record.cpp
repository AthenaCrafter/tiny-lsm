#include "../../include/wal/record.h"

#include <cstddef>
#include <cstring>

namespace tiny_lsm {

Record Record::createRecord(uint64_t tranc_id) {
  Record record;
  record.record_len_ = basic_record_len;
  record.tranc_id_ = tranc_id;
  record.operation_type_ = OperationType::CREATE;
  return record;
}
Record Record::commitRecord(uint64_t tranc_id) {
  Record record;
  record.record_len_ = basic_record_len;
  record.tranc_id_ = tranc_id;
  record.operation_type_ = OperationType::COMMIT;
  return record;
}
Record Record::rollbackRecord(uint64_t tranc_id) {
  Record record;
  record.record_len_ = basic_record_len;
  record.tranc_id_ = tranc_id;
  record.operation_type_ = OperationType::ROLLBACK;
  return record;
}
Record Record::deleteRecord(uint64_t tranc_id, const std::string &key) {
  Record record;
  record.record_len_ = basic_record_len + sizeof(uint16_t) + key.length();
  record.tranc_id_ = tranc_id;
  record.operation_type_ = OperationType::PUT;
  record.key_ = key;
  return record;
}
Record Record::putRecord(uint64_t tranc_id, const std::string &key, const std::string &value) {
  Record record;
  record.record_len_ = basic_record_len + 2 * sizeof(uint16_t) + key.length() + value.length();
  record.tranc_id_ = tranc_id;
  record.operation_type_ = OperationType::PUT;
  record.key_ = key;
  record.value_ = value;
  return record;
}

std::vector<uint8_t> Record::encode() const {
  std::vector<uint8_t> data;
  data.resize(record_len_);
  void *dst = data.data();

  // record_len (16bit)
  memcpy(dst, &record_len_, sizeof(uint16_t));
  dst += sizeof(uint16_t);

  // tranc_id (64bit)
  memcpy(dst, &tranc_id_, sizeof(uint64_t));
  dst += sizeof(uint64_t);

  // operation_type (8bit)
  uint8_t op_num = static_cast<uint8_t>(operation_type_);
  memcpy(dst, &op_num, sizeof(uint8_t));
  dst += sizeof(uint8_t);

  // key
  if (operation_type_ == OperationType::DELETE || operation_type_ == OperationType::PUT) {
    uint16_t key_len = key_.length();
    memcpy(dst, &key_len, sizeof(uint16_t));
    dst += sizeof(uint16_t);
    memcpy(dst, key_.data(), key_.length());
    dst += key_.length();
  }

  // value
  if (operation_type_ == OperationType::PUT) {
    uint16_t value_len = value_.length();
    memcpy(dst, &value_len, sizeof(uint16_t));
    dst += sizeof(uint16_t);
    memcpy(dst, value_.data(), value_.length());
    dst += value_.length();
  }
  return data;
}
std::vector<Record> Record::decode(const std::vector<uint8_t> &data) {
  std::vector<Record> result;

  size_t idx = 0;
  void *src = (void *)data.data();
  uint16_t key_len = 0, value_len = 0;
  uint8_t op_num = 0;

  while (idx < data.size()) {
    Record record;

    // record_len
    memcpy(&record.record_len_, src, sizeof(uint16_t));
    src += sizeof(uint16_t);
    idx += record.record_len_;

    // tranc_id
    memcpy(&record.tranc_id_, src, sizeof(uint64_t));
    src += sizeof(uint64_t);

    // op
    memcpy(&op_num, src, sizeof(uint8_t));
    src += sizeof(uint8_t);
    record.operation_type_ = static_cast<OperationType>(op_num);

    // key
    if (record.operation_type_ == OperationType::PUT ||
        record.operation_type_ == OperationType::DELETE) {
      memcpy(&key_len, src, sizeof(uint16_t));
      src += sizeof(uint16_t);
      record.key_.assign(reinterpret_cast<const char *>(src), key_len);
      src += key_len;
    }

    // value
    if (record.operation_type_ == OperationType::PUT) {
      memcpy(&value_len, src, sizeof(uint16_t));
      src += sizeof(uint16_t);
      record.value_.assign(reinterpret_cast<const char *>(src), value_len);
      src += value_len;
    }

    result.push_back(record);
  }
  return result;
}

void Record::print() const {
  std::cout << "Record: tranc_id=" << tranc_id_
            << ", operation_type=" << static_cast<int>(operation_type_) << ", key=" << key_
            << ", value=" << value_ << std::endl;
}

bool Record::operator==(const Record &other) const {
  if (tranc_id_ != other.tranc_id_ || operation_type_ != other.operation_type_) {
    return false;
  }

  // 不需要 key 和 value 比较的情况
  if (operation_type_ == OperationType::CREATE || operation_type_ == OperationType::COMMIT ||
      operation_type_ == OperationType::ROLLBACK) {
    return true;
  }

  // 需要 key 比较的情况
  if (operation_type_ == OperationType::DELETE) {
    return key_ == other.key_;
  }

  // 需要 key 和 value 比较的情况
  return key_ == other.key_ && value_ == other.value_;
}
bool Record::operator!=(const Record &other) const { return !(*this == other); }
}  // namespace tiny_lsm