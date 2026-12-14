// 报警状态机转移测试（FR-ALARM-03 / SRS 17.2 / 附录 B.4 相关）。
#include "ilrm/alarm/state_machine.hpp"
#include <gtest/gtest.h>

using namespace ilrm::alarm;

TEST(ILRM, normal_to_unack_via_activate) {
  Record r;
  r = step(r, Event::Activate, false);
  EXPECT_EQ(r.state, State::Unack);
  EXPECT_EQ(r.acknowledged, false);
  EXPECT_TRUE(is_ack_required(r.state));
  EXPECT_TRUE(is_active_alarm(r.state));
}

TEST(ILRM, unack_ack_then_return_to_normal) {
  Record r = step(Record{}, Event::Activate, false);
  r = step(r, Event::Ack, true);
  EXPECT_EQ(r.state, State::Acked);
  EXPECT_EQ(r.acknowledged, true);
  r = step(r, Event::ReturnNormal, true);
  EXPECT_EQ(r.state, State::Normal);
  EXPECT_EQ(r.acknowledged, false);
}

TEST(ILRM, return_before_ack_goes_rtnun) {
  Record r = step(Record{}, Event::Activate, false);
  r = step(r, Event::ReturnNormal, false); // 恢复但未确认
  EXPECT_EQ(r.state, State::RtnUnack);
  EXPECT_TRUE(is_ack_required(r.state));
  r = step(r, Event::Ack, false);
  EXPECT_EQ(r.state, State::Normal);
  EXPECT_EQ(r.acknowledged, false);
}

TEST(ILRM, shelve_then_unshelve_returns_to_active_ack) {
  Record r = step(Record{}, Event::Activate, false);
  r = step(r, Event::Ack, true);           // → Acked（已确认）
  r = step(r, Event::Shelve, true);        // → Shelved
  EXPECT_EQ(r.state, State::Shelved);
  EXPECT_EQ(r.acknowledged, true);
  r = step(r, Event::Unshelve, true);      // 条件仍活跃 + 已确认 → Acked
  EXPECT_EQ(r.state, State::Acked);
}

TEST(ILRM, shelve_then_unshelve_condition_cleared) {
  Record r = step(Record{}, Event::Activate, false);
  r = step(r, Event::Shelve, false);       // 未确认搁置
  r = step(r, Event::Unshelve, false);     // 条件已恢复 + 未确认 → RtnUnack
  EXPECT_EQ(r.state, State::RtnUnack);
}

TEST(ILRM, suppress_design_blocks_activation) {
  Record r = step(Record{}, Event::SuppressDesign, false);
  EXPECT_EQ(r.state, State::DSuppr);
  r = step(r, Event::Activate, false);     // 抑制中 Activate 无效
  EXPECT_EQ(r.state, State::DSuppr);
  r = step(r, Event::UnsuppressDesign, true); // 解除且条件活跃 → Unack
  EXPECT_EQ(r.state, State::Unack);
}

TEST(ILRM, run_suppress_then_release) {
  Record r = step(Record{}, Event::SuppressRun, false);
  EXPECT_EQ(r.state, State::RunSuppr);
  r = step(r, Event::UnsuppressRun, false); // 解除且条件已恢复 → Normal
  EXPECT_EQ(r.state, State::Normal);
}

TEST(ILRM, out_of_service_round_trip) {
  Record r = step(Record{}, Event::OutOfService, false);
  EXPECT_EQ(r.state, State::OutOfService);
  r = step(r, Event::Activate, false);      // OOS 中不评估越限
  EXPECT_EQ(r.state, State::OutOfService);
  r = step(r, Event::ReturnService, true);  // 恢复服务且条件活跃 → Unack
  EXPECT_EQ(r.state, State::Unack);
}

TEST(ILRM, invalid_event_is_noop) {
  Record r = step(Record{}, Event::ReturnNormal, false); // Normal 下 ReturnNormal 无效
  EXPECT_EQ(r.state, State::Normal);
  Record r2 = step(Record{}, Event::Ack, false);          // Normal 下 Ack 无效
  EXPECT_EQ(r2.state, State::Normal);
}

TEST(ILRM, full_cycle_retrigger) {
  Record r = step(Record{}, Event::Activate, false);   // Unack
  r = step(r, Event::ReturnNormal, false);             // RtnUnack
  r = step(r, Event::Activate, false);                 // 再次活跃 → Unack
  EXPECT_EQ(r.state, State::Unack);
  EXPECT_EQ(r.acknowledged, false);
  r = step(r, Event::Ack, true);                       // Acked
  r = step(r, Event::ReturnNormal, true);              // Normal
  EXPECT_EQ(r.state, State::Normal);
}

TEST(ILRM, to_string_smoke) {
  EXPECT_EQ(std::string(to_string(State::Normal)), std::string("NORM"));
  EXPECT_EQ(std::string(to_string(Event::Ack)), std::string("Ack"));
}
