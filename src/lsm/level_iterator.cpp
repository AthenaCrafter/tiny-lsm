#include "../../include/lsm/level_iterator.h"

#include <memory>
#include <shared_mutex>
#include <string>

#include "../../include/lsm/engine.h"
#include "../../include/sst/concact_iterator.h"
#include "../../include/sst/sst.h"
#include "iterator/iterator.h"

namespace tiny_lsm {

LevelIterator::LevelIterator(std::shared_ptr<LSMEngine> engine, uint64_t max_tranc_id)
    : engine_(engine), max_tranc_id_(max_tranc_id), rlock_(engine_->ssts_mtx) {
  // 成员变量获取sst读锁
  current_ = std::make_shared<value_type>("", "");

  // TODO: 修改 memtable.begin 使其返回一个指针, 避免拷贝
  std::shared_ptr<HeapIterator> mem_iter_ptr = std::make_shared<HeapIterator>();
  *mem_iter_ptr = engine_->memtable.begin(max_tranc_id_);
  iter_vec_.push_back(mem_iter_ptr);

  // L0
  std::vector<SearchItem> item_vec;
  for (auto &sst_id : engine_->level_sst_ids[0]) {
    auto sst = engine_->ssts[sst_id];
    for (auto iter = sst->begin(max_tranc_id_); iter.is_valid() && iter != sst->end(); ++iter) {
      if (max_tranc_id_ != 0 && iter.get_tranc_id() > max_tranc_id_) {
        continue;
      }
      item_vec.emplace_back(iter.key(), iter.value(), -sst_id, 0, iter.get_tranc_id());
    }
  }
  std::shared_ptr<HeapIterator> l0_iter_ptr =
      std::make_shared<HeapIterator>(item_vec, max_tranc_id);
  iter_vec_.push_back(l0_iter_ptr);

  // L1 and other
  for (auto &[level, sst_id_list] : engine_->level_sst_ids) {
    if (level == 0) {
      continue;
    }
    std::vector<std::shared_ptr<SST>> ssts;
    for (auto &sst_id : sst_id_list) {
      ssts.push_back(engine_->ssts[sst_id]);
    }
    std::shared_ptr<ConcactIterator> level_i_iter_ptr =
        std::make_shared<ConcactIterator>(ssts, max_tranc_id);
    iter_vec_.push_back(level_i_iter_ptr);
  }

  while (!is_end()) {
    auto [min_idx, _] = get_min_key_idx();
    cur_idx_ = min_idx;
    update_current();
    if (current_->second.size() != 0) {
      break;
    }
    skip_key(current_->first);
  }
}

BaseIterator::value_type LevelIterator::operator*() const { return *current_; }
BaseIterator::pointer LevelIterator::operator->() const { return current_.get(); }
BaseIterator &LevelIterator::operator++() {
  skip_key(current_->first);

  // 重新选择key最小的迭代器
  while (!is_end()) {
    auto [min_idx, _] = get_min_key_idx();
    cur_idx_ = min_idx;
    update_current();
    if (current_->second.size() != 0) {
      break;
    }
    skip_key(current_->first);
  }
  return *this;
}

bool LevelIterator::operator==(const BaseIterator &other) const {
  if (other.get_type() != IteratorType::LevelIterator) {
    return false;
  }
  if (other.is_valid() && is_valid()) {
    return (*other).first == current_->first && (*other).second == current_->second;
  }
  return !other.is_valid() && !is_valid();
}
bool LevelIterator::operator!=(const BaseIterator &other) const { return !(*this == other); }

IteratorType LevelIterator::get_type() const { return IteratorType::LevelIterator; }
bool LevelIterator::is_valid() const { return !is_end(); }
bool LevelIterator::is_end() const {
  for (auto &iter : iter_vec_) {
    if ((*iter).is_valid()) {
      return false;
    }
  }
  return true;
}

uint64_t LevelIterator::get_tranc_id() const { return max_tranc_id_; }

std::pair<size_t, std::string> LevelIterator::get_min_key_idx() const {
  size_t min_idx = 0;
  std::string min_key = "";
  for (size_t i = 0; i < iter_vec_.size(); ++i) {
    if (!iter_vec_[i]->is_valid()) {
      continue;
    }

    auto cur_key = (**iter_vec_[i]).first;
    if (min_key == "") {
      // 第一次初始化
      min_key = cur_key;
      min_idx = i;
    } else if (cur_key.size() < min_key.size() ||
               (cur_key.size() == min_key.size() && cur_key < min_key)) {
      // 更新最小key和索引
      min_key = cur_key;
      min_idx = i;
    } else if (cur_key == min_key) {
      // key相同时, 事务id大的排前面
      if (max_tranc_id_ != 0) {
        if ((*iter_vec_[i]).get_tranc_id() > (*iter_vec_[min_idx]).get_tranc_id()) {
          min_idx = i;
        }
      }
    }
  }
  return std::make_pair(min_idx, min_key);
}
void LevelIterator::skip_key(const std::string &key) {
  for (size_t i = 0; i < iter_vec_.size(); ++i) {
    while ((*iter_vec_[i]).is_valid() && (**iter_vec_[i]).first == key) {
      ++(*iter_vec_[i]);
    }
  }
}
void LevelIterator::update_current() const {
  if (!(*iter_vec_[cur_idx_]).is_valid()) {
    throw std::runtime_error("LevelIterator is invalid");
  }
  auto cur_kv = *(*iter_vec_[cur_idx_]);
  current_->first = cur_kv.first;
  current_->second = cur_kv.second;
}

}  // namespace tiny_lsm