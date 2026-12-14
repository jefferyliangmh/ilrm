// 主备冗余测试（FR-冗余）。
#include "ilrm/redundancy/failover.hpp"
#include <gtest/gtest.h>

using namespace ilrm::redundancy;

TEST(ILRM, heartbeat_stale_check) {
  const uint64_t now = 1'000'000'000ULL * 1'000'000'000ULL;
  EXPECT_TRUE(!heartbeat_stale(now - 500'000'000ULL, now, 1'000'000'000ULL)); // 500ms < 1s
  EXPECT_TRUE(heartbeat_stale(now - 1'000'000'000ULL, now, 1'000'000'000ULL)); // 刚好 1s
  EXPECT_TRUE(heartbeat_stale(now - 2'000'000'000ULL, now, 1'000'000'000ULL)); // 2s 超时
}

TEST(ILRM, failover_backup_promotes) {
  EXPECT_EQ(static_cast<int>(failover(Role::Backup, true)), static_cast<int>(Role::Primary));   // 主失联 → 备份晋升
  EXPECT_EQ(static_cast<int>(failover(Role::Backup, false)), static_cast<int>(Role::Backup));   // 主存活 → 备份保持
  EXPECT_EQ(static_cast<int>(failover(Role::Primary, true)), static_cast<int>(Role::Primary));  // 晋升后主仍失联 → 保持接管
  EXPECT_EQ(static_cast<int>(failover(Role::Primary, false)), static_cast<int>(Role::Backup));  // 主恢复 → 备份退位
}

TEST(ILRM, arbitrate_split_brain) {
  // 对端不可达 → 自己为主
  EXPECT_EQ(static_cast<int>(arbitrate(Role::Backup, 1, false, 2)), static_cast<int>(Role::Primary));
  // 对端优先级更高 → 自己为备
  EXPECT_EQ(static_cast<int>(arbitrate(Role::Primary, 1, true, 2)), static_cast<int>(Role::Backup));
  // 自己优先级更高 → 维持主
  EXPECT_EQ(static_cast<int>(arbitrate(Role::Primary, 3, true, 2)), static_cast<int>(Role::Primary));
}
