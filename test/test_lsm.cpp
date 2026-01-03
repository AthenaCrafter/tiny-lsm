#include "../include/logger/logger.h"
#include "../include/lsm/engine.h"
#include "../include/lsm/level_iterator.h"
#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include <string>
#include <unordered_map>

using namespace ::tiny_lsm;

class LSMTest : public ::testing::Test {
protected:
  void SetUp() override {
    test_dir = "/tmp/test_lsm_data/";
    if (std::filesystem::exists(test_dir)) {
      std::filesystem::remove_all(test_dir);
    }
    std::filesystem::create_directory(test_dir);
  }

  void TearDown() override {
    if (std::filesystem::exists(test_dir)) {
      std::filesystem::remove_all(test_dir);
    }
  }

  std::string test_dir;
};

// TEST_F(LSMTest, BasicOperations) {
//   LSM lsm(test_dir);

//   lsm.put("key1", "value1");
//   EXPECT_EQ(lsm.get("key1").value(), "value1");

//   lsm.put("key1", "new_value");
//   EXPECT_EQ(lsm.get("key1").value(), "new_value");

//   lsm.remove("key1");
//   EXPECT_FALSE(lsm.get("key1").has_value());

//   EXPECT_FALSE(lsm.get("nonexistent").has_value());
// }

// TEST_F(LSMTest, MixedOperations) {
//   LSM lsm(test_dir);
//   std::map<std::string, std::string> reference;

//   // Perform mixed operations
//   lsm.put("key1", "value1");
//   reference["key1"] = "value1";

//   lsm.put("key2", "value2");
//   reference["key2"] = "value2";

//   lsm.remove("key1");
//   reference.erase("key1");

//   lsm.put("key3", "value3");
//   reference["key3"] = "value3";

//   for (const auto &[key, value] : reference) {
//     EXPECT_EQ(lsm.get(key).value(), value);
//   }
//   EXPECT_FALSE(lsm.get("key1").has_value());
// }

// TEST_F(LSMTest, LargeScaleOperations) {
//   LSM lsm(test_dir);
//   std::vector<std::pair<std::string, std::string>> data;

//   for (int i = 0; i < 1000; i++) {
//     std::string key = "key" + std::to_string(i);
//     std::string value = "value" + std::to_string(i);
//     lsm.put(key, value);
//     data.emplace_back(key, value);
//   }

//   for (const auto &[key, value] : data) {
//     EXPECT_EQ(lsm.get(key).value(), value);
//   }
// }

// TEST_F(LSMTest, Persistence) {
//   std::unordered_map<std::string, std::string> kvs;
//   int num = 100000;
//   {
//     LSM lsm(test_dir);
//     for (int i = 0; i < num; ++i) {
//       std::string key = "key" + std::to_string(i);
//       std::string value = "value" + std::to_string(i);
//       lsm.put(key, value);
//       kvs[key] = value;

//       // if (i % 10 == 0 && i != 0) {
//       //   std::string del_key = "key" + std::to_string(i - 10);
//       //   lsm.remove(del_key);
//       //   kvs.erase(del_key);
//       // }
//     }
//   }

//   LSM lsm(test_dir);
//   for (int i = 0; i < num; ++i) {
//     std::string key = "key" + std::to_string(i);
//     auto result = lsm.get(key, true);
//     if (kvs.find(key) != kvs.end()) {
//       // EXPECT_TRUE(result.has_value());
//       if(result.has_value()) {
//         EXPECT_EQ(result.value(), kvs[key]);
//       } else {
//         std::cout << "does not have value " << key << std::endl;
//       }
//     } else {
//       EXPECT_FALSE(result.has_value());
//     }
//   }
//   EXPECT_FALSE(lsm.get("nonexistent").has_value());
// }

// TEST_F(LSMTest, IteratorOperations) {
//   LSM lsm(test_dir);
//   std::map<std::string, std::string> reference;

//   for (int i = 0; i < 100; i++) {
//     std::string key = "key" + std::to_string(i);
//     std::string value = "value" + std::to_string(i);
//     lsm.put(key, value);
//     reference[key] = value;
//   }

//   auto it = lsm.begin(0);
//   auto ref_it = reference.begin();

//   while (it != lsm.end() && ref_it != reference.end()) {
//     EXPECT_EQ(it->first, ref_it->first);
//     EXPECT_EQ(it->second, ref_it->second);
//     ++it;
//     ++ref_it;
//   }

//   EXPECT_EQ(it == lsm.end(), ref_it == reference.end());
// }

// TEST_F(LSMTest, MonotonyPredicate) {
//   LSM lsm(test_dir);

//   for (int i = 0; i < 100; i++) {
//     std::ostringstream oss_key;
//     std::ostringstream oss_value;
//     oss_key << "key" << std::setw(2) << std::setfill('0') << i;
//     oss_value << "value" << std::setw(2) << std::setfill('0') << i;
//     std::string key = oss_key.str();
//     std::string value = oss_value.str();
//     lsm.put(key, value);
//     if (i == 50) {
//       lsm.flush();
//     }
//   }

//   auto predicate = [](const std::string &key) -> int {
//     int key_num = std::stoi(key.substr(3));
//     if (key_num < 20) {
//       return 1;
//     }
//     if (key_num > 60) {
//       return -1;
//     }
//     return 0;
//   };

//   // Call the method under test
//   auto result = lsm.lsm_iters_monotony_predicate(0, predicate);

//   // Check if the result is not empty
//   ASSERT_TRUE(result.has_value());

//   // Extract the iterators from the result
//   auto [start, end] = result.value();

//   // Verify the range of keys returned by the iterators
//   std::set<std::string> expected_keys;
//   for (int i = 20; i <= 60; i++) {
//     std::ostringstream oss;
//     oss << "key" << std::setw(2) << std::setfill('0') << i;
//     expected_keys.insert(oss.str());
//   }

//   std::set<std::string> actual_keys;
//   for (auto it = start; it != end; ++it) {
//     actual_keys.insert(it->first);
//   }

//   EXPECT_EQ(actual_keys, expected_keys);
// }

// TEST_F(LSMTest, TrancIdTest) {
//   // LSMEngine 才能手动控制事务id
//   LSMEngine lsm(test_dir);

//   // key00-key20 先插入, 此时事务id为1
//   for (int i = 0; i < 20; i++) {
//     std::ostringstream oss_key;
//     oss_key << "key" << std::setw(2) << std::setfill('0') << i;
//     std::string key = oss_key.str();
//     lsm.put(key, "tranc1", 1);
//   }
//   lsm.flush();

//   // key00-key10 再插入, 此时事务id为2
//   for (int i = 0; i < 10; i++) {
//     std::ostringstream oss_key;
//     oss_key << "key" << std::setw(2) << std::setfill('0') << i;
//     std::string key = oss_key.str();
//     lsm.put(key, "tranc2", 2);
//   }

//   // 在事务id为1时进行遍历, 事务id为2的记录是不可见的
//   for (int i = 0; i < 20; i++) {
//     std::ostringstream oss_key;
//     oss_key << "key" << std::setw(2) << std::setfill('0') << i;
//     std::string key = oss_key.str();

//     auto result = lsm.get(key, 1);

//     EXPECT_EQ(result.value().first, "tranc1");
//   }

//   // 在事务id为2时进行遍历, 事务id为2的记录现在是可见的了
//   for (int i = 0; i < 20; i++) {
//     std::ostringstream oss_key;
//     oss_key << "key" << std::setw(2) << std::setfill('0') << i;
//     std::string key = oss_key.str();

//     auto result = lsm.get(key, 2);
//     if (i < 10) {
//       EXPECT_EQ(result.value().first, "tranc2");
//     } else {
//       EXPECT_EQ(result.value().first, "tranc1");
//     }
//   }
// }

// TEST_F(LSMTest, TranContextTest) {
//   LSM lsm(test_dir);
//   auto tran_ctx = lsm.begin_tran(IsolationLevel::REPEATABLE_READ);

//   tran_ctx->put("key1", "value1");
//   tran_ctx->put("key2", "value2");

//   auto query = lsm.get("key1");
//   // 事务还没有提交, 应该查不到数据
//   EXPECT_FALSE(query.has_value());

//   auto commit_res = tran_ctx->commit();
//   EXPECT_TRUE(commit_res);

//   // 事务已经提交, 应该可以查到数据
//   query = lsm.get("key1");
//   EXPECT_EQ(query.value(), "value1");
//   query = lsm.get("key2");
//   EXPECT_EQ(query.value(), "value2");

//   auto tran_ctx2 = lsm.begin_tran(IsolationLevel::REPEATABLE_READ);
//   tran_ctx2->put("key1", "value1");
//   tran_ctx2->put("key2", "value2");

//   lsm.put("key2", "value22");

//   auto commit_result = tran_ctx2->commit();
//   EXPECT_FALSE(commit_result);
// }

TEST_F(LSMTest, Recover) {
  {
    LSM lsm(test_dir);

    // lsm.put("xxx  ", "yyy");

    auto tran_ctx = lsm.begin_tran(IsolationLevel::REPEATABLE_READ);

    for (int i = 0; i < 100; i++) {
      std::ostringstream oss_key;
      std::ostringstream oss_value;
      oss_key << "key" << std::setw(2) << std::setfill('0') << i;
      oss_value << "value" << std::setw(2) << std::setfill('0') << i;
      std::string key = oss_key.str();
      std::string value = oss_value.str();
      tran_ctx->put(key, value);
    }

    tran_ctx->commit(true);
  }
  
  {
    LSM lsm(test_dir);

    for (int i = 0; i < 100; i++) {
      std::ostringstream oss_key;
      std::ostringstream oss_value;
      oss_key << "key" << std::setw(2) << std::setfill('0') << i;
      oss_value << "value" << std::setw(2) << std::setfill('0') << i;
      std::string key = oss_key.str();
      std::string value = oss_value.str();
      auto result = lsm.get(key);
      EXPECT_TRUE(result.has_value());
      if(result.has_value()) {
        EXPECT_EQ(result.value(), value);
      }
    }
  }
}

int main(int argc, char **argv) {
  testing::InitGoogleTest(&argc, argv);
  init_spdlog_file();
  return RUN_ALL_TESTS();
}