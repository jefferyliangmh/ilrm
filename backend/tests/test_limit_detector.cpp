// 越限检测（开/关延时 + 死区）测试（FR-ALARM-02 / FR-FLOW-01 死区语义）。
#include "ilrm/alarm/limit_detector.hpp"
#include "ilrm/common/timestamp.hpp"
#include "mini_test.hpp"

using namespace ilrm::alarm;
using namespace ilrm;

TEST(high_limit_with_on_delay) {
  LimitDetector::Config c;
  c.kind = LimitKind::High;
  c.setpoint = 100.0;
  c.deadband = 5.0;
  c.on_delay_ns = ms_to_ns(100);
  LimitDetector d(c);

  EXPECT(!d.update(90.0, ms_to_ns(0)).has_value());   // 未越限
  EXPECT(!d.update(110.0, ms_to_ns(50)).has_value()); // 越限但未到开延时（候选自 50ms 起算）
  auto ev = d.update(110.0, ms_to_ns(160));           // 候选持续 110ms ≥ 开延时 100ms
  EXPECT(ev.has_value());
  EXPECT_EQ(*ev, Event::Activate);
  EXPECT(d.active());
}

TEST(high_limit_with_deadband_off_delay) {
  LimitDetector::Config c;
  c.kind = LimitKind::High;
  c.setpoint = 100.0;
  c.deadband = 5.0;
  c.off_delay_ns = ms_to_ns(50);
  LimitDetector d(c);

  d.update(110.0, ms_to_ns(0)); // 立即激活（无开延时）
  EXPECT(d.active());
  // High 死区回差：需 ≤ setpoint - deadband = 95 才算回到正常带
  EXPECT(!d.update(90.0, ms_to_ns(20)).has_value());  // 回到正常带但未到关延时
  auto ev = d.update(90.0, ms_to_ns(100));            // 持续在带内超过关延时
  EXPECT(ev.has_value());
  EXPECT_EQ(*ev, Event::ReturnNormal);
  EXPECT(!d.active());
}

TEST(deadband_prevents_chatter) {
  LimitDetector::Config c;
  c.kind = LimitKind::High;
  c.setpoint = 100.0;
  c.deadband = 5.0;
  LimitDetector d(c);

  d.update(110.0, ms_to_ns(0)); // active
  EXPECT(d.active());
  // 在死区带内但未低于 setpoint-deadband=95，不触发恢复
  EXPECT(!d.update(96.0, ms_to_ns(10)).has_value());
  EXPECT(d.active());
}

TEST(low_limit) {
  LimitDetector::Config c;
  c.kind = LimitKind::Low;
  c.setpoint = 20.0;
  c.deadband = 2.0;
  LimitDetector d(c);

  d.update(15.0, ms_to_ns(0)); // 越下限
  EXPECT(d.active());
  // 恢复到 20+2=22 以上才算恢复
  EXPECT(!d.update(21.0, ms_to_ns(10)).has_value());
  EXPECT(d.active());
  auto ev = d.update(22.5, ms_to_ns(20));
  EXPECT(ev.has_value());
  EXPECT_EQ(*ev, Event::ReturnNormal);
}

TEST(clock_backward_jump_guard) {
  LimitDetector::Config c;
  c.kind = LimitKind::High;
  c.setpoint = 100.0;
  c.on_delay_ns = ms_to_ns(100);
  LimitDetector d(c);

  d.update(110.0, ms_to_ns(90)); // 开始计时
  EXPECT(!d.active());
  d.update(110.0, ms_to_ns(30)); // 时钟回拨：重置计时，不误判
  EXPECT(!d.active());
  d.update(110.0, ms_to_ns(140)); // 从 30 起又过 110ms
  EXPECT(d.active());
}

TEST(reset_clears_state) {
  LimitDetector::Config c;
  c.kind = LimitKind::High;
  c.setpoint = 100.0;
  LimitDetector d(c);
  d.update(110.0, ms_to_ns(0));
  EXPECT(d.active());
  d.reset();
  EXPECT(!d.active());
}
