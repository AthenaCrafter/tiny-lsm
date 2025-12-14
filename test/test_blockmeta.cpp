#include "../include/block/blockmeta.h"
#include "../include/logger/logger.h"
#include <gtest/gtest.h>

using namespace ::tiny_lsm;

class BlockMetaTest : public ::testing::Test {
  friend class BlockMeta;
protected:
  std::vector<BlockMeta> createTestMetas() {
    std::vector<BlockMeta> metas;

    // Block 1: offset=0, "a100" -> "a199"
    BlockMeta meta1;
    meta1.offset_ = 0;
    meta1.first_key_ = "a100";
    meta1.last_key_ = "a199";
    metas.push_back(meta1);

    // Block 2: offset=100, "a200" -> "a299"
    BlockMeta meta2;
    meta2.offset_ = 100;
    meta2.first_key_ = "a200";
    meta2.last_key_ = "a299";
    metas.push_back(meta2);

    // Block 3: offset=200, "a300" -> "a399"
    BlockMeta meta3;
    meta3.offset_ = 200;
    meta3.first_key_ = "a300";
    meta3.last_key_ = "a399";
    metas.push_back(meta3);

    return metas;
  }
};

TEST_F(BlockMetaTest, BasicEncodeDecodeTest) {
  auto original_metas = createTestMetas();
  std::vector<uint8_t> encoded_data;

  BlockMeta::encode_meta_to_slice(original_metas, encoded_data);
  EXPECT_FALSE(encoded_data.empty());

  auto decoded_metas = BlockMeta::decode_meta_from_slice(encoded_data);

  ASSERT_EQ(original_metas.size(), decoded_metas.size());
  for (size_t i = 0; i < original_metas.size(); i++) {
    EXPECT_EQ(original_metas[i].offset_, decoded_metas[i].offset_);
    EXPECT_EQ(original_metas[i].first_key_, decoded_metas[i].first_key_);
    EXPECT_EQ(original_metas[i].last_key_, decoded_metas[i].last_key_);
  }
}

TEST_F(BlockMetaTest, EmptyMetaTest) {
  std::vector<BlockMeta> empty_metas;
  std::vector<uint8_t> encoded_data;

  BlockMeta::encode_meta_to_slice(empty_metas, encoded_data);
  EXPECT_FALSE(encoded_data.empty()); // 至少应该包含元素个数和哈希值

  auto decoded_metas = BlockMeta::decode_meta_from_slice(encoded_data);
  EXPECT_TRUE(decoded_metas.empty());
}

TEST_F(BlockMetaTest, SpecialCharTest) {
  std::vector<BlockMeta> metas;
  BlockMeta meta;
  meta.offset_ = 0;
  meta.first_key_ = std::string("key\0with\0null", 12);
  meta.last_key_ = std::string("value\0with\0null", 14);
  metas.push_back(meta);

  std::vector<uint8_t> encoded_data;
  BlockMeta::encode_meta_to_slice(metas, encoded_data);

  auto decoded_metas = BlockMeta::decode_meta_from_slice(encoded_data);
  ASSERT_EQ(decoded_metas.size(), 1);
  EXPECT_EQ(decoded_metas[0].first_key_, std::string("key\0with\0null", 12));
  EXPECT_EQ(decoded_metas[0].last_key_, std::string("value\0with\0null", 14));
}

TEST_F(BlockMetaTest, ErrorHandlingTest) {
  // 测试解码无效数据
  std::vector<uint8_t> invalid_data = {1, 2, 3}; // 太短
  EXPECT_THROW(BlockMeta::decode_meta_from_slice(invalid_data), std::runtime_error);

  // 测试空vector
  std::vector<uint8_t> empty_data;
  EXPECT_THROW(BlockMeta::decode_meta_from_slice(empty_data), std::runtime_error);

  // 测试损坏的数据（修改哈希值）
  auto metas = createTestMetas();
  std::vector<uint8_t> encoded_data;
  BlockMeta::encode_meta_to_slice(metas, encoded_data);
  encoded_data.back() ^= 1; // 修改最后一个字节（哈希值的一部分）
  EXPECT_THROW(BlockMeta::decode_meta_from_slice(encoded_data), std::runtime_error);
}

// 修改大数据量测试，确保 key 有序
TEST_F(BlockMetaTest, LargeDataTest) {
  std::vector<BlockMeta> large_metas;
  const int n = 1000;

  for (int i = 0; i < n; i++) {
    BlockMeta meta;
    meta.offset_ = i * 100;

    char first_key[16], last_key[16];
    snprintf(first_key, sizeof(first_key), "key%03d00", i);
    snprintf(last_key, sizeof(last_key), "key%03d99", i);

    meta.first_key_ = first_key;
    meta.last_key_ = last_key;
    large_metas.push_back(meta);
  }

  std::vector<uint8_t> encoded_data;
  BlockMeta::encode_meta_to_slice(large_metas, encoded_data);
  auto decoded_metas = BlockMeta::decode_meta_from_slice(encoded_data);

  ASSERT_EQ(large_metas.size(), decoded_metas.size());
  for (int i = 0; i < n; i++) {
    EXPECT_EQ(large_metas[i].offset_, decoded_metas[i].offset_);
    EXPECT_EQ(large_metas[i].first_key_, decoded_metas[i].first_key_);
    EXPECT_EQ(large_metas[i].last_key_, decoded_metas[i].last_key_);

    // 验证相邻 block 之间的顺序
    if (i > 0) {
      EXPECT_LT(decoded_metas[i - 1].last_key_, decoded_metas[i].first_key_);
    }
  }
}

TEST_F(BlockMetaTest, OrderTest) {
  auto metas = createTestMetas();

  // 验证每个 block 内的顺序
  for (const auto &meta : metas) {
    EXPECT_LT(meta.first_key_, meta.last_key_);
  }

  // 验证相邻 block 之间的顺序
  for (size_t i = 1; i < metas.size(); i++) {
    EXPECT_LT(metas[i - 1].last_key_, metas[i].first_key_);
  }
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  init_spdlog_file();
  return RUN_ALL_TESTS();
}