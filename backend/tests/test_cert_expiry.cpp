// 证书到期检查测试（FR-SEC-05）。
#include "ilrm/security/cert_expiry.hpp"
#include <gtest/gtest.h>

using namespace ilrm::security;

TEST(ILRM, cert_expiry_days_future) {
  const uint64_t now = 1'000'000'000ULL * 1'000'000'000ULL; // 1e18 ns
  EXPECT_EQ(expiry_days(now + 30 * kDayNs, now), 30);
  EXPECT_EQ(expiry_days(now + kDayNs - 1, now), 0); // 不足 1 天 → 0
}

TEST(ILRM, cert_expiry_days_past) {
  const uint64_t now = 1'000'000'000ULL * 1'000'000'000ULL;
  EXPECT_EQ(expiry_days(now - 1, now), -1);        // 刚过期
  EXPECT_EQ(expiry_days(now - 5 * kDayNs, now), -5); // 过期整 5 天
}

TEST(ILRM, cert_expiry_alarm) {
  const uint64_t now = 1'000'000'000ULL * 1'000'000'000ULL;
  EXPECT_TRUE(expiry_alarm(now + 10 * kDayNs, now, 30));   // 剩余 10 天 < 30 阈值
  EXPECT_TRUE(!expiry_alarm(now + 40 * kDayNs, now, 30));  // 剩余 40 天 > 30 阈值
  EXPECT_TRUE(expiry_alarm(now - 1, now, 30));             // 已过期
}

TEST(ILRM, cert_expiry_level) {
  const uint64_t now = 1'000'000'000ULL * 1'000'000'000ULL;
  EXPECT_EQ(expiry_level(now - 1, now, 30), 1);        // 过期
  EXPECT_EQ(expiry_level(now + 10 * kDayNs, now, 30), 2); // 即将到期
  EXPECT_EQ(expiry_level(now + 100 * kDayNs, now, 30), 0); // 正常
}
