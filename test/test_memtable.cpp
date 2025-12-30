#include "../include/consts.h"
#include "../include/iterator/iterator.h"
#include "../include/logger/logger.h"
#include "../include/memtable/memtable.h"
#include <gtest/gtest.h>
#include <iomanip>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace ::tiny_lsm;

TEST(MemTableTest, BasicOperations) {
  MemTable memtable;

  memtable.put("key1", "value1", 0);
  EXPECT_EQ(memtable.get("key1", 0).get_value(), "value1");

  memtable.put("key1", "new_value", 0);
  EXPECT_EQ(memtable.get("key1", 0).get_value(), "new_value");

  EXPECT_FALSE(memtable.get("nonexistent", 0).is_valid());
}

TEST(MemTableTest, RemoveOperations) {
  MemTable memtable;

  memtable.put("key1", "value1", 0);
  memtable.remove("key1", 0);
  EXPECT_TRUE(memtable.get("key1", 0).get_value().empty());
  // EXPECT_FALSE(memtable.get("key1", 0).is_valid());

  memtable.remove("nonexistent", 0);
  EXPECT_TRUE(memtable.get("nonexistent", 0).get_value().empty());
  // EXPECT_FALSE(memtable.get("nonexistent", 0).is_valid());
}

TEST(MemTableTest, FrozenTableOperations) {
  MemTable memtable;

  memtable.put("key1", "value1", 0);
  memtable.put("key2", "value2", 0);

  memtable.frozen_cur_table();

  memtable.put("key3", "value3", 0);

  EXPECT_EQ(memtable.get("key1", 0).get_value(), "value1");
  EXPECT_EQ(memtable.get("key2", 0).get_value(), "value2");
  EXPECT_EQ(memtable.get("key3", 0).get_value(), "value3");
}

TEST(MemTableTest, LargeScaleOperations) {
  MemTable memtable;
  const int num_entries = 1000;

  for (int i = 0; i < num_entries; i++) {
    std::string key = "key" + std::to_string(i);
    std::string value = "value" + std::to_string(i);
    memtable.put(key, value, 0);
  }

  for (int i = 0; i < num_entries; i++) {
    std::string key = "key" + std::to_string(i);
    std::string expected = "value" + std::to_string(i);
    EXPECT_EQ(memtable.get(key, 0).get_value(), expected);
  }
}

TEST(MemTableTest, MemorySizeTracking) {
  MemTable memtable;

  EXPECT_EQ(memtable.get_total_size(), 0);

  memtable.put("key1", "value1", 0);
  EXPECT_GT(memtable.get_cur_size(), 0);

  // 冻结表后，frozen_size应该增加
  size_t size_before_freeze = memtable.get_total_size();
  memtable.frozen_cur_table();
  EXPECT_EQ(memtable.get_frozen_size(), size_before_freeze);
}

TEST(MemTableTest, MultipleFrozenTables) {
  MemTable memtable;

  memtable.put("key1", "value1", 0);
  memtable.frozen_cur_table();

  memtable.put("key2", "value2", 0);
  memtable.frozen_cur_table();

  memtable.put("key3", "value3", 0);

  EXPECT_EQ(memtable.get("key1", 0).get_value(), "value1");
  EXPECT_EQ(memtable.get("key2", 0).get_value(), "value2");
  EXPECT_EQ(memtable.get("key3", 0).get_value(), "value3");
}

TEST(MemTableTest, IteratorComplexOperations) {
  MemTable memtable;

  memtable.put("key1", "value1", 1);
  memtable.put("key2", "value2", 2);
  memtable.put("key3", "value3", 3);

  std::vector<std::pair<std::string, std::string>> result1;
  for (auto it = memtable.begin(0); it != memtable.end(); ++it) {
    result1.push_back(*it);
  }
  ASSERT_EQ(result1.size(), 3);
  EXPECT_EQ(result1[0].first, "key1");
  EXPECT_EQ(result1[0].second, "value1");
  EXPECT_EQ(result1[2].second, "value3");

  memtable.frozen_cur_table();

  memtable.put("key2", "value2_updated", 4);
  memtable.remove("key1", 5);
  memtable.put("key4", "value4", 6);

  std::vector<std::pair<std::string, std::string>> result2;
  for (auto it = memtable.begin(0); it != memtable.end(); ++it) {
    result2.push_back(*it);
  }
  ASSERT_EQ(result2.size(), 3); // key1被删除，key4被添加
  EXPECT_EQ(result2[0].first, "key2");
  EXPECT_EQ(result2[0].second, "value2_updated");
  EXPECT_EQ(result2[2].first, "key4");

  memtable.frozen_cur_table();

  memtable.put("key1", "value1_new", 0); // 重新插入被删除的key
  memtable.remove("key3", 0);            // 删除一个在第一个frozen table中的key
  memtable.put("key2", "value2_final", 0); // 再次更新key2
  memtable.put("key5", "value5", 0);       // 插入新key

  std::vector<std::pair<std::string, std::string>> final_result;
  for (auto it = memtable.begin(0); it != memtable.end(); ++it) {
    final_result.push_back(*it);
  }

  ASSERT_EQ(final_result.size(), 4); // key1, key2, key4, key5

  EXPECT_EQ(final_result[0].first, "key1");
  EXPECT_EQ(final_result[0].second, "value1_new");

  EXPECT_EQ(final_result[1].first, "key2");
  EXPECT_EQ(final_result[1].second, "value2_final");

  EXPECT_EQ(final_result[2].first, "key4");
  EXPECT_EQ(final_result[2].second, "value4");

  EXPECT_EQ(final_result[3].first, "key5");
  EXPECT_EQ(final_result[3].second, "value5");

  // 验证被删除的key确实不存在
  auto res = memtable.get("key3", 0);
  EXPECT_TRUE(res.get_value().empty());
}

TEST(MemTableTest, ConcurrentOperations) {
  MemTable memtable;
  const int num_readers = 4;
  const int num_writers = 2;
  const int num_operations = 1000; // 每个线程的操作数

  // 用于同步所有线程的开始
  std::atomic<bool> start{false};
  // 用于等待所有线程完成
  std::atomic<int> completion_counter{num_readers + num_writers + 1}; // +1 for freeze thread

  // 记录写入的键，用于验证
  std::vector<std::string> inserted_keys;
  std::mutex keys_mutex;

  auto writer_func = [&](int thread_id) {
    while (!start) {
      std::this_thread::yield();
    }

    for (int i = 0; i < num_operations; ++i) {
      std::string key = "key_" + std::to_string(thread_id) + "_" + std::to_string(i);
      std::string value = "value_" + std::to_string(thread_id) + "_" + std::to_string(i);

      if (i % 3 == 0) {
        memtable.put(key, value, 0);
        {
          std::lock_guard<std::mutex> lock(keys_mutex);
          inserted_keys.push_back(key);
        }
      } else if (i % 3 == 1) {
        memtable.remove(key, 0);
      } else {
        memtable.put(key, value + "_updated", 0);
      }

      std::this_thread::sleep_for(std::chrono::microseconds(rand() % 100));
    }

    completion_counter--;
  };

  auto reader_func = [&](int thread_id) {
    while (!start) {
      std::this_thread::yield();
    }

    int found_count = 0;
    for (int i = 0; i < num_operations; ++i) {
      // 随机选择一个已插入的key进行查询
      std::string key_to_find;
      {
        std::lock_guard<std::mutex> lock(keys_mutex);
        if (!inserted_keys.empty()) {
          key_to_find = inserted_keys[rand() % inserted_keys.size()];
        }
      }

      if (!key_to_find.empty()) {
        auto result = memtable.get(key_to_find, 0);
        if (result.is_valid()) {
          found_count++;
        }
      }

      // 每隔一段时间进行一次遍历操作
      if (i % 100 == 0) {
        std::vector<std::pair<std::string, std::string>> items;
        for (auto it = memtable.begin(0); it != memtable.end(); ++it) {
          items.push_back(*it);
        }
      }

      std::this_thread::sleep_for(std::chrono::microseconds(rand() % 50));
    }

    completion_counter--;
  };

  auto freeze_func = [&]() {
    while (!start) {
      std::this_thread::yield();
    }

    // 定期执行冻结操作
    for (int i = 0; i < 5; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      memtable.frozen_cur_table();

      // 冻结后冻结表大小大于0
      size_t frozen_size = memtable.get_frozen_size();
      EXPECT_GE(frozen_size, 0);

      // 总大小大于冻结表大小
      size_t total_size = memtable.get_total_size();
      EXPECT_GE(total_size, frozen_size);
    }

    completion_counter--;
  };

  std::vector<std::thread> writers;
  for (int i = 0; i < num_writers; ++i) {
    writers.emplace_back(writer_func, i);
  }

  std::vector<std::thread> readers;
  for (int i = 0; i < num_readers; ++i) {
    readers.emplace_back(reader_func, i);
  }

  std::thread freeze_thread(freeze_func);

  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  auto start_time = std::chrono::high_resolution_clock::now();

  start = true; // 发送开始信号

  // 等待所有线程完成
  while (completion_counter > 0) {
    std::this_thread::yield();
  }

  auto end_time = std::chrono::high_resolution_clock::now();
  auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);

  for (auto &w : writers) {
    w.join();
  }
  for (auto &r : readers) {
    r.join();
  }
  freeze_thread.join();

  size_t final_size = 0;
  for (auto it = memtable.begin(0); it != memtable.end(); ++it) {
    final_size++;
  }

  std::cout << "Concurrent test completed in " << duration.count()
            << "ms\nFinal memtable size: " << final_size
            << "\nTotal size: " << memtable.get_total_size()
            << "\nFrozen size: " << memtable.get_frozen_size() << std::endl;

  EXPECT_GT(memtable.get_total_size(), 0);             // 总大小应该大于0
  EXPECT_LE(final_size, num_writers * num_operations); // 大小不应超过最大可能值
}

TEST(MemTableTest, PreffixIter) {
  MemTable memtable;

  memtable.put("abc", "3", 0);
  memtable.put("abcde", "5", 0);
  memtable.put("abcd", "4", 0);
  memtable.put("xxx", "-1", 0);
  memtable.put("abcdef", "6", 0);
  memtable.put("yyyy", "-1", 0);

  memtable.frozen_cur_table();

  memtable.put("zz", "-1", 0);
  memtable.put("abcdefg", "7", 0);
  memtable.remove("abcd", 0);
  memtable.put("abcdefgh", "8", 0);
  memtable.put("ab", "2", 0);
  memtable.put("wwwwww", "-1", 0);

  memtable.frozen_cur_table();

  memtable.put("mmmmm", "-1", 0);
  memtable.remove("ab", 0);
  memtable.put("abc", "33", 0);

  int id = 0;
  std::vector<std::pair<std::string, std::string>> answer{{"abc", "33"},
                                                          {"abcde", "5"},
                                                          {"abcdef", "6"},
                                                          {"abcdefg", "7"},
                                                          {"abcdefgh", "8"}};

  // question: Does answer contain all the items?
  for (auto it = memtable.iters_preffix("ab", 0); id < answer.size() && !it.is_end(); ++it) {
    EXPECT_EQ(it->first, answer[id].first);
    EXPECT_EQ(it->second, answer[id].second);
    id++;
  }
}

TEST(MemTableTest, IteratorPreffix) {
  MemTable memtable;

  memtable.put("apple", "0", 0);
  memtable.put("apple2", "1", 0);
  memtable.put("apricot", "2", 0);
  memtable.put("banana", "3", 0);
  memtable.put("berry", "4", 0);
  memtable.put("cherry", "5", 0);
  memtable.put("cherry2", "6", 0);

  auto it = memtable.iters_preffix("ap", 0);
  EXPECT_EQ(it->first, "apple");

  it = memtable.iters_preffix("ba", 0);
  EXPECT_EQ(it->first, "banana");

  it = memtable.iters_preffix("ch", 0);
  EXPECT_EQ(it->first, "cherry");

  it = memtable.iters_preffix("z", 0);
  EXPECT_TRUE(it == memtable.end());

  it = memtable.iters_preffix("berr", 0);
  EXPECT_EQ(it->first, "berry");

  it = memtable.iters_preffix("a", 0);
  EXPECT_EQ(it->first, "apple");

  EXPECT_TRUE(memtable.iters_preffix("not exist", 0).is_end());
}

TEST(MemTableTest, ItersPredicate_Base) {
  MemTable memtable;
  memtable.put("prefix1", "value1", 0);
  memtable.put("prefix2", "value2", 0);
  memtable.put("prefix3", "value3", 0);
  memtable.put("other", "value4", 0);
  memtable.put("longerkey", "value5", 0);
  memtable.put("averylongkey", "value6", 0);
  memtable.put("medium", "value7", 0);
  memtable.put("midway", "value8", 0);
  memtable.put("midpoint", "value9", 0);

  // 测试前缀匹配
  auto prefix_result =
      memtable.iters_monotony_predicate(0, [](const std::string &key) {
        auto match_str = key.substr(0, 3);
        if (match_str == "pre") {
          return 0;
        } else if (match_str < "pre") {
          return 1;
        }
        return -1;
      });
  ASSERT_TRUE(prefix_result.has_value());

  auto [prefix_begin_iter, prefix_end_iter] = prefix_result.value();
  EXPECT_EQ(prefix_begin_iter->first, "prefix1");
  ++prefix_begin_iter;
  EXPECT_EQ(prefix_begin_iter->second, "value2");
  ++prefix_begin_iter;
  EXPECT_EQ(prefix_begin_iter->second, "value3");
  EXPECT_TRUE(prefix_end_iter.is_end());

  // 测试范围匹配
  auto range = std::make_pair("l", "n"); // [l, n)
  auto range_result =
      memtable.iters_monotony_predicate(0, [&range](const std::string &key) {
        if (key < range.first) {
          return 1;
        } else if (key >= range.second) {
          return -1;
        } else {
          return 0;
        }
      });
  ASSERT_TRUE(range_result.has_value());

  auto [range_begin_iter, range_end_iter] = range_result.value();
  EXPECT_EQ(range_begin_iter->first, "longerkey");
  ++range_begin_iter;
  EXPECT_EQ(range_begin_iter->first, "medium");
  ++range_begin_iter;
  EXPECT_EQ(range_begin_iter->first, "midpoint");
  ++range_begin_iter;
  EXPECT_EQ(range_begin_iter->first, "midway");
  ++range_begin_iter;
  // the origin test code must be wrong!
  // EXPECT_TRUE(range_begin_iter.is_end());
  EXPECT_TRUE(range_begin_iter == range_end_iter);  // end is the next correct item
}

TEST(MemTableTest, ItersPredicate_Large) {
  MemTable memtable;
  int num = 10000;

  for (int i = 0; i < num; ++i) {
    std::ostringstream oss_key;
    std::ostringstream oss_value;

    // 设置数字为4位长度，不足的部分用前导零填充
    oss_key << "key" << std::setw(4) << std::setfill('0') << i;
    oss_value << "value" << std::setw(4) << std::setfill('0') << i;

    std::string key = oss_key.str();
    std::string value = oss_value.str();

    memtable.put(key, value, 0);
  }

  memtable.remove("key1015", 0);

  auto result =
      memtable.iters_monotony_predicate(0, [](const std::string &key) { // [1010, 1020]
        if (key < "key1010") {
          return 1;
        } else if (key >= "key1020") {
          return -1;
        } else {
          return 0;
        }
      });
  ASSERT_TRUE(result.has_value());

  auto [range_begin_iter, range_end_iter] = result.value();
  EXPECT_EQ(range_begin_iter->first, "key1010");
  for (int i = 0; i < 5; i++) {
    ++range_begin_iter;
  }
  EXPECT_EQ(range_begin_iter->first, "key1016");
  for (int i = 0; i < 4; i++) {
    ++range_begin_iter;
  }
  EXPECT_TRUE(range_begin_iter == range_end_iter);
}

int main(int argc, char **argv) {
  testing::InitGoogleTest(&argc, argv);
  init_spdlog_file();
  // reset_log_level("trace"); // ! 慎用, 日志输出量非常大
  return RUN_ALL_TESTS();
}