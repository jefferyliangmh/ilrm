// 首出报警测试（alarm 模块「首出」）。
#include "ilrm/alarm/first_out.hpp"
#include <gtest/gtest.h>

using namespace ilrm::alarm;

TEST(ILRM, first_out_earliest) {
  FirstOutTracker t;
  t.record(100, 1'000'000'000ULL);
  t.record(101, 2'000'000'000ULL);
  t.record(102, 3'000'000'000ULL);
  // 窗口 10s，最早是 100
  EXPECT_EQ(t.first_out(5'000'000'000ULL, 10'000'000'000ULL), static_cast<uint64_t>(100));
  EXPECT_TRUE(t.is_first_out(100, 5'000'000'000ULL, 10'000'000'000ULL));
  EXPECT_TRUE(!t.is_first_out(101, 5'000'000'000ULL, 10'000'000'000ULL));
}

TEST(ILRM, first_out_window_filters) {
  FirstOutTracker t;
  t.record(100, 1'000'000'000ULL);       // 10s 前（窗口外）
  t.record(101, 9'000'000'000ULL);       // 1s 前（窗口内）
  // 窗口 2s：只有 101
  EXPECT_EQ(t.first_out(10'000'000'000ULL, 2'000'000'000ULL), static_cast<uint64_t>(101));
}

TEST(ILRM, first_out_empty) {
  FirstOutTracker t;
  EXPECT_EQ(t.first_out(1'000'000'000ULL, 1'000'000'000ULL), static_cast<uint64_t>(0));
}
