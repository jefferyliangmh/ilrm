// 容量计算书核对（P-10）：验证样本结构体大小 ≤ 128B，并核对日增量与 72h 补传字节。
#include "ilrm/common/sample.hpp"
#include <gtest/gtest.h>

using namespace ilrm;

TEST(ILRM, sample_size_within_128) {
  // SRS：每样本 ≤ 128B（Protobuf 与磁盘日志形态）
  EXPECT_TRUE(sizeof(Sample) <= 128);
}

TEST(ILRM, capacity_daily_estimate) {
  // 日增量：311 样本/秒 × 86400 秒 ≈ 26.87M 样本/日
  constexpr double kSamplesPerDay = 311.0 * 86400.0;
  // 磁盘日志形态：sizeof(Sample) 字节/样本
  const double day_bytes = kSamplesPerDay * static_cast<double>(sizeof(Sample));
  // 72h 补传 ≈ 日增量 × 3 × 1.3（SRS P-10 公式）
  const double spool_bytes = day_bytes * 3.0 * 1.3;
  // 合理性：spool 应在 GB 量级（本机磁盘可容纳）
  EXPECT_TRUE(spool_bytes > 1.0e9);         // > 1 GB
  EXPECT_TRUE(spool_bytes < 100.0e9);       // < 100 GB
}
