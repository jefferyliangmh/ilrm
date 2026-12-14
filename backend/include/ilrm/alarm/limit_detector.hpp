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
  Deviation = 4,   // 偏差：|value - setpoint| >= deviation_limit
  Rate = 5,        // 变化率：|(value - prev)/dt| >= rate_limit
};

// 越限检测器：开延时 / 关延时 + 死区（回差）。纯逻辑，时间由调用方注入（SRS 17.2）。
// 支持 高/高高/低/低低/偏差/变化率（FR-ALARM-01 检测类型）。
class LimitDetector {
public:
  struct Config {
    LimitKind kind = LimitKind::High;
    double setpoint = 0.0;        // 越限/偏差基准
    double deadband = 0.0;        // 绝对死区（回差）
    double deviation_limit = 0.0; // 偏差限（Deviation 用）
    double rate_limit = 0.0;      // 变化率限（单位/秒，Rate 用）
    uint64_t on_delay_ns = 0;     // 开延时
    uint64_t off_delay_ns = 0;    // 关延时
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
  // 变化率检测：上一次值 + 时间（FR-ALARM-01 Rate）
  double prev_value_ = 0.0;
  uint64_t prev_time_ns_ = 0;
  bool has_prev_ = false;
};

} // namespace ilrm::alarm
