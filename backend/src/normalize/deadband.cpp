#include "ilrm/normalize/deadband.hpp"

#include <cmath>

namespace ilrm::normalize {

bool Deadband::should_publish(double value, uint64_t now_ns, bool first) noexcept {
  if (first || !has_last_) {
    last_published_ = value;
    last_published_ns_ = now_ns;
    has_last_ = true;
    return true;
  }

  const uint64_t since = (now_ns >= last_published_ns_)
                             ? (now_ns - last_published_ns_)
                             : 0; // 时钟回拨：视为 0，不触发心跳/限速放行

  // 最大沉默间隔（心跳）：超过即发布，即使值未变。
  if (cfg_.max_silence_interval_ns > 0 && since >= cfg_.max_silence_interval_ns) {
    last_published_ = value;
    last_published_ns_ = now_ns;
    return true;
  }

  const bool changed = std::fabs(value - last_published_) >= threshold();
  if (changed && since >= cfg_.min_publish_interval_ns) {
    last_published_ = value;
    last_published_ns_ = now_ns;
    return true;
  }
  // 变化但受限速，或未变化：不发布。last_published 保留旧值，限速窗口过后下次采样仍可触发。
  return false;
}

} // namespace ilrm::normalize
