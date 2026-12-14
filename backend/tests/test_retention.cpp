// 数据保留策略测试（FR-HIST/容量）。
#include "ilrm/hist/retention.hpp"
#include <gtest/gtest.h>

using namespace ilrm::hist;

TEST(ILRM, retention_tier) {
  const RetentionPolicy p;
  EXPECT_EQ(static_cast<int>(tier_of(0, p)), static_cast<int>(Tier::Raw));
  EXPECT_EQ(static_cast<int>(tier_of(7, p)), static_cast<int>(Tier::Raw));   // 边界含 7 天
  EXPECT_EQ(static_cast<int>(tier_of(8, p)), static_cast<int>(Tier::Minute));
  EXPECT_EQ(static_cast<int>(tier_of(30, p)), static_cast<int>(Tier::Minute));
  EXPECT_EQ(static_cast<int>(tier_of(31, p)), static_cast<int>(Tier::Hour));
  EXPECT_EQ(static_cast<int>(tier_of(365, p)), static_cast<int>(Tier::Hour));
  EXPECT_EQ(static_cast<int>(tier_of(366, p)), static_cast<int>(Tier::Day));
}

TEST(ILRM, retention_raw_expired) {
  const RetentionPolicy p;
  EXPECT_TRUE(!raw_expired(7, p));
  EXPECT_TRUE(raw_expired(8, p));
}

TEST(ILRM, retention_should_delete) {
  const RetentionPolicy p;
  EXPECT_TRUE(!should_delete(365, p));
  EXPECT_TRUE(should_delete(366, p));
}
