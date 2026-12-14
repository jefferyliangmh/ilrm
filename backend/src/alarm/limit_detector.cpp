#include "ilrm/alarm/limit_detector.hpp"

namespace ilrm::alarm {

bool LimitDetector::over_limit(double v) const noexcept {
  switch (cfg_.kind) {
    case LimitKind::High:
    case LimitKind::HighHigh:
      return v >= cfg_.setpoint;
    case LimitKind::Low:
    case LimitKind::LowLow:
      return v <= cfg_.setpoint;
    case LimitKind::Deviation: {
      const double d = (v >= cfg_.setpoint) ? (v - cfg_.setpoint) : (cfg_.setpoint - v);
      return d >= cfg_.deviation_limit;
    }
    case LimitKind::Rate:
      return false;  // 变化率在 update() 里计算（需 prev 值/时间）
  }
  return false;
}

bool LimitDetector::back_in_normal(double v) const noexcept {
  switch (cfg_.kind) {
    case LimitKind::High:
    case LimitKind::HighHigh:
      return v <= cfg_.setpoint - cfg_.deadband;
    case LimitKind::Low:
    case LimitKind::LowLow:
      return v >= cfg_.setpoint + cfg_.deadband;
    case LimitKind::Deviation: {
      const double d = (v >= cfg_.setpoint) ? (v - cfg_.setpoint) : (cfg_.setpoint - v);
      return d <= cfg_.deviation_limit - cfg_.deadband;
    }
    case LimitKind::Rate:
      return false;  // 由 update() 的 over 变量决定恢复
  }
  return false;
}

std::optional<Event> LimitDetector::update(double value, uint64_t now_ns) noexcept {
  // 变化率检测：先更新 prev 值/时间，计算 |rate|（FR-ALARM-01 Rate）
  bool over = false;
  if (cfg_.kind == LimitKind::Rate) {
    double rate = 0.0;
    if (has_prev_ && now_ns > prev_time_ns_) {
      const double dt_s = static_cast<double>(now_ns - prev_time_ns_) / 1e9;
      if (dt_s > 0) rate = (value - prev_value_) / dt_s;
    }
    prev_value_ = value;
    prev_time_ns_ = now_ns;
    has_prev_ = true;
    const double ar = rate >= 0 ? rate : -rate;
    over = ar >= cfg_.rate_limit;
  } else {
    over = over_limit(value);
  }

  if (!active_) {
    if (over) {
      if (!candidate_) {
        candidate_ = true;
        candidate_since_ns_ = now_ns;
      }
      // 时钟回拨防护：时间戳倒退时重置计时起点。
      if (now_ns < candidate_since_ns_) candidate_since_ns_ = now_ns;
      if (now_ns - candidate_since_ns_ >= cfg_.on_delay_ns) {
        active_ = true;
        candidate_ = false;
        recovery_ = false;
        return Event::Activate;
      }
    } else {
      candidate_ = false; // 未持续越限，回退重新计时
    }
    return std::nullopt;
  }

  // 活跃中：等待回到死区带内并持续 off_delay。
  const bool normal = (cfg_.kind == LimitKind::Rate) ? !over : back_in_normal(value);
  if (normal) {
    if (!recovery_) {
      recovery_ = true;
      recovery_since_ns_ = now_ns;
    }
    if (now_ns < recovery_since_ns_) recovery_since_ns_ = now_ns;
    if (now_ns - recovery_since_ns_ >= cfg_.off_delay_ns) {
      active_ = false;
      recovery_ = false;
      return Event::ReturnNormal;
    }
  } else {
    recovery_ = false;
  }
  return std::nullopt;
}

void LimitDetector::reset() noexcept {
  active_ = false;
  candidate_ = false;
  recovery_ = false;
  has_prev_ = false;
}

} // namespace ilrm::alarm
