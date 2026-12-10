// 发布死区 / 限速 / 心跳测试（FR-FLOW-01）。
#include "ilrm/normalize/deadband.hpp"
#include "ilrm/common/timestamp.hpp"
#include "mini_test.hpp"

using namespace ilrm::normalize;
using namespace ilrm;

TEST(first_sample_always_publishes) {
  Deadband d({});
  EXPECT(d.should_publish(1.0, s_to_ns(0), /*first=*/false));
}

TEST(absolute_deadband) {
  DeadbandConfig c;
  c.absolute = 1.0;
  Deadband d(c);
  EXPECT(d.should_publish(10.0, s_to_ns(0), true));
  EXPECT(!d.should_publish(10.4, s_to_ns(1)));   // 变化 < 1.0
  EXPECT(d.should_publish(11.1, s_to_ns(2)));    // 变化 ≥ 1.0
}

TEST(relative_deadband) {
  DeadbandConfig c;
  c.relative_fraction = 0.01; // 1%
  c.span = 100.0;             // 阈值 = 1.0
  Deadband d(c);
  EXPECT(d.should_publish(0.0, s_to_ns(0), true));
  EXPECT(!d.should_publish(0.5, s_to_ns(1)));
  EXPECT(d.should_publish(1.5, s_to_ns(2)));
}

TEST(min_publish_interval_limits_rate) {
  DeadbandConfig c;
  c.absolute = 0.1;
  c.min_publish_interval_ns = ms_to_ns(100);
  Deadband d(c);
  EXPECT(d.should_publish(0.0, s_to_ns(0), true));
  EXPECT(!d.should_publish(5.0, ms_to_ns(50)));  // 变化大但受限速
  EXPECT(d.should_publish(5.0, ms_to_ns(150)));  // 过了最小间隔
}

TEST(max_silence_heartbeat) {
  DeadbandConfig c;
  c.absolute = 100.0; // 值几乎不变
  c.max_silence_interval_ns = s_to_ns(10);
  Deadband d(c);
  EXPECT(d.should_publish(50.0, s_to_ns(0), true));
  EXPECT(!d.should_publish(50.0, s_to_ns(5)));   // 未变且未到心跳
  EXPECT(d.should_publish(50.0, s_to_ns(11)));   // 心跳
}
