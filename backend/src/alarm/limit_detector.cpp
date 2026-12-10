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
  }
  return false;
}

std::optional<Event> LimitDetector::update(double value, uint64_t now_ns) noexcept {
  if (!active_) {
    if (over_limit(value)) {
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
  if (back_in_normal(value)) {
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
}

} // namespace ilrm::alarm
