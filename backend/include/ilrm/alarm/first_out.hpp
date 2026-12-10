#pragma once
// 首出（first-out）报警（alarm 模块「首出」）：在时间窗口内最早发生的报警标记为「首出」（根因），
// 其余为后果报警。纯逻辑，可单测；报警流水线集成时按 alarm_id 打标。
#include <algorithm>
#include <cstdint>
#include <vector>

namespace ilrm::alarm {

struct FirstOutEvent {
  uint64_t alarm_id;
  uint64_t ts_ns;
};

class FirstOutTracker {
public:
  void record(uint64_t alarm_id, uint64_t ts_ns) {
    events_.push_back({alarm_id, ts_ns});
    prune(ts_ns);
  }

  // 返回时间窗口（now - window_ns, now] 内最早发生的报警 id（首出）；无则 0
  uint64_t first_out(uint64_t now_ns, uint64_t window_ns) const {
    uint64_t first_id = 0;
    uint64_t first_ts = UINT64_MAX;
    for (const auto& e : events_) {
      if (now_ns >= e.ts_ns && now_ns - e.ts_ns <= window_ns && e.ts_ns < first_ts) {
        first_ts = e.ts_ns;
        first_id = e.alarm_id;
      }
    }
    return first_id;
  }

  // 判断某报警是否为首出
  bool is_first_out(uint64_t alarm_id, uint64_t now_ns, uint64_t window_ns) const {
    return first_out(now_ns, window_ns) == alarm_id;
  }

  size_t size() const { return events_.size(); }

private:
  void prune(uint64_t now_ns) {
    constexpr uint64_t kMaxWindowNs = 3600ULL * 1'000'000'000ULL; // 1h 上限
    events_.erase(std::remove_if(events_.begin(), events_.end(),
        [&](const FirstOutEvent& e) { return now_ns - e.ts_ns > kMaxWindowNs; }),
        events_.end());
  }

  std::vector<FirstOutEvent> events_;
};

} // namespace ilrm::alarm
