// 垂直薄片演示（仅标准库，无外部依赖）：模拟器 → 死区/质量 → 越限检测 → 报警状态机 → CSV。
// 对应 SRS 阶段 1 的核心逻辑链路，用于在无 Drogon/QuestDB 环境下验证端到端正确性。
#include <cmath>
#include <cstdio>

#include "ilrm/alarm/limit_detector.hpp"
#include "ilrm/alarm/state_machine.hpp"
#include "ilrm/common/quality.hpp"
#include "ilrm/common/sample.hpp"
#include "ilrm/common/timestamp.hpp"
#include "ilrm/dedup/dedup.hpp"
#include "ilrm/normalize/deadband.hpp"
#include "ilrm/normalize/quality_map.hpp"

using namespace ilrm;
using namespace ilrm::alarm;
using namespace ilrm::normalize;
using namespace ilrm::dedup;

int main() {
  // 温度点：High 报警 100.0，死区回差 2.0，开延时 200 ms
  LimitDetector::Config tc;
  tc.kind = LimitKind::High;
  tc.setpoint = 100.0;
  tc.deadband = 2.0;
  tc.on_delay_ns = ms_to_ns(200);
  LimitDetector temp_det(tc);
  Record temp_alarm;

  // 发布死区：绝对 0.5，最小发布间隔 50 ms，最大沉默 1 s
  DeadbandConfig dbc;
  dbc.absolute = 0.5;
  dbc.min_publish_interval_ns = ms_to_ns(50);
  dbc.max_silence_interval_ns = s_to_ns(1);
  Deadband db(dbc);

  SequenceDedup seq;
  uint64_t seq_no = 0;

  std::printf("t_ms,point_id,value,published,quality,alarm_state\n");
  for (int i = 0; i < 300; ++i) {
    const uint64_t now = ms_to_ns(static_cast<uint64_t>(i) * 10); // 10 ms 步进，共 3 s
    const double t = static_cast<double>(i) * 0.01;               // 秒
    // 温度：周期 2 s、幅度 30、基准 90 → [60,120]，周期内跨过 100
    const double temp = 90.0 + 30.0 * std::sin(2.0 * 3.141592653589793 * t / 2.0);

    // 模拟器 → 样本
    Sample s;
    s.point_id = 1;
    s.ingress_ts_ns = now;
    s.source_ts_ns = now; // 模拟器提供源时间
    s.value_type = static_cast<uint8_t>(ValueType::Double);
    s.value_double = temp;
    s.sequence = ++seq_no;

    // 归一化：质量（演示恒 Good）
    QualityInput qi;
    qi.source_time_present = true;
    const Quality q = map_quality(qi);
    s.quality = static_cast<uint8_t>(q);

    // 死区：是否发布
    const bool pub = db.should_publish(temp, now, i == 0);
    const bool acc = seq.accept(s.sequence);

    // 报警：越限检测 → 状态机
    if (auto ev = temp_det.update(temp, now)) {
      temp_alarm = step(temp_alarm, *ev, temp_det.active());
    }
    // 模拟操作员：在约 1.2 s 时对未确认报警做一次确认
    if (i == 120 && temp_alarm.state == State::Unack) {
      temp_alarm = step(temp_alarm, Event::Ack, temp_det.active());
    }

    if (pub && acc) {
      std::printf("%llu,%llu,%.3f,1,%s,%s\n",
                  static_cast<unsigned long long>(now / 1'000'000ULL),
                  static_cast<unsigned long long>(s.point_id),
                  temp,
                  quality_name(static_cast<Quality>(s.quality)),
                  to_string(temp_alarm.state));
    }
  }

  std::fprintf(stderr, "final alarm state=%s ack_required=%d active=%d\n",
               to_string(temp_alarm.state),
               is_ack_required(temp_alarm.state) ? 1 : 0,
               is_active_alarm(temp_alarm.state) ? 1 : 0);
  return 0;
}
