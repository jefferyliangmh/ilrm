// 去重 + 时间跳变测试（FR-HIST / FR-TIME-05 / SRS 17.3）。
#include "ilrm/dedup/dedup.hpp"
#include "ilrm/time/clock.hpp"
#include "ilrm/common/timestamp.hpp"
#include <gtest/gtest.h>

using namespace ilrm::dedup;
using namespace ilrm::time;
using namespace ilrm;

TEST(ILRM, sequence_dedup_accepts_monotonic) {
  SequenceDedup d;
  EXPECT_TRUE(d.accept(1));
  EXPECT_TRUE(d.accept(2));
  EXPECT_TRUE(d.accept(3));
}

TEST(ILRM, sequence_dedup_rejects_duplicate_and_reorder) {
  SequenceDedup d;
  EXPECT_TRUE(d.accept(5));
  EXPECT_TRUE(!d.accept(5));  // 重复
  EXPECT_TRUE(!d.accept(4));  // 乱序（旧样本）
  EXPECT_TRUE(d.accept(6));
}

TEST(ILRM, alarm_idempotency_skips_replay) {
  AlarmIdempotency a;
  AlarmKey k{42, ms_to_ns(100)};
  EXPECT_TRUE(a.should_process(k));
  EXPECT_TRUE(!a.should_process(k)); // 补传重放同键：跳过
  AlarmKey k2{42, ms_to_ns(200)};
  EXPECT_TRUE(a.should_process(k2)); // 不同源时间：新事件
  EXPECT_EQ(a.size(), static_cast<std::size_t>(2));
}

TEST(ILRM, clock_monitor_detects_forward_jump) {
  ClockMonitor cm(s_to_ns(1));
  EXPECT_EQ(cm.observe(s_to_ns(0)), ClockMonitor::Verdict::Normal);
  EXPECT_EQ(cm.observe(s_to_ns(1)), ClockMonitor::Verdict::Normal);       // ≤1s
  EXPECT_EQ(cm.observe(s_to_ns(3)), ClockMonitor::Verdict::ForwardJump);  // 跳 2s
}

TEST(ILRM, clock_monitor_detects_backward_jump) {
  ClockMonitor cm(s_to_ns(1));
  cm.observe(s_to_ns(100));
  EXPECT_EQ(cm.observe(s_to_ns(99)), ClockMonitor::Verdict::Normal);       // 回拨 1s（不超阈值）
  EXPECT_EQ(cm.observe(s_to_ns(90)), ClockMonitor::Verdict::BackwardJump); // 回拨 9s
}
