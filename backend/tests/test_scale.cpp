// 归一化量程换算测试（normalize 模块「量程」）。
#include "ilrm/normalize/scale.hpp"
#include <gtest/gtest.h>

using namespace ilrm::normalize;

TEST(ILRM, scale_linear) {
  const ScaleConfig c{4.0, 20.0, 0.0, 100.0, "%"};
  EXPECT_NEAR(scale(4.0, c), 0.0, 1e-9);    // 4mA → 0%
  EXPECT_NEAR(scale(20.0, c), 100.0, 1e-9); // 20mA → 100%
  EXPECT_NEAR(scale(12.0, c), 50.0, 1e-9);  // 12mA → 50%
}

TEST(ILRM, scale_reverse) {
  const ScaleConfig c{4.0, 20.0, 0.0, 100.0, "%"};
  EXPECT_NEAR(unscale(0.0, c), 4.0, 1e-9);
  EXPECT_NEAR(unscale(100.0, c), 20.0, 1e-9);
  EXPECT_NEAR(unscale(50.0, c), 12.0, 1e-9);
}

TEST(ILRM, scale_zero_span) {
  const ScaleConfig c{5.0, 5.0, 0.0, 100.0, "%"}; // raw_span=0
  EXPECT_NEAR(scale(5.0, c), 0.0, 1e-9);  // 除零保护 → eng_low
  EXPECT_NEAR(unscale(50.0, c), 5.0, 1e-9); // 除零保护 → raw_low
}
