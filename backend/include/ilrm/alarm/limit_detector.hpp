#pragma once
#include <cstdint>
#include <optional>

#include "ilrm/alarm/state_machine.hpp"

namespace ilrm::alarm {

enum class LimitKind : uint8_t {
  High = 0,
  HighHigh = 1,
  Low = 2,
  LowLow = 3,
};

// 越限检测器：开延时 / 关延时 + 死区（回差）。纯逻辑，时间由调用方注入（SRS 17.2）。
// 值越限进入“候选”计时，持续 on_delay 后置活跃并发 Activate；
// 值回到死区带内持续 off_delay 后置非活跃并发 ReturnNormal。
// 对时钟回拨有防护（now < since 时重置计时起点）。
class LimitDetector {
public:
  struct Config {
    LimitKind kind = LimitKind::High;
    double setpoint = 0.0;
    double deadband = 0.0;       // 绝对死区（回差）
    uint64_t on_delay_ns = 0;    // 开延时
    uint64_t off_delay_ns = 0;   // 关延时
  };

  LimitDetector() noexcept = default;
  explicit LimitDetector(Config cfg) noexcept : cfg_(cfg) {}

  // 每次样本更新：返回应投递给状态机的事件（Activate / ReturnNormal），无事件返回空。
  [[nodiscard]] std::optional<Event> update(double value, uint64_t now_ns) noexcept;

  [[nodiscard]] bool active() const noexcept { return active_; }
  void reset() noexcept;

private:
  [[nodiscard]] bool over_limit(double v) const noexcept;
  [[nodiscard]] bool back_in_normal(double v) const noexcept;

  Config cfg_;
  bool active_ = false;
  bool candidate_ = false;
  uint64_t candidate_since_ns_ = 0;
  bool recovery_ = false;
  uint64_t recovery_since_ns_ = 0;
};

} // namespace ilrm::alarm
