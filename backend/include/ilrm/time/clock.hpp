#pragma once
#include <cstdint>

namespace ilrm::time {

// 时钟跳变监测（FR-TIME-05）：相邻 now_ns 差超过阈值（默认 1 s）判定跳变。
class ClockMonitor {
public:
  enum class Verdict : uint8_t {
    Normal = 0,
    ForwardJump = 1,  // 向前跳（> 阈值）
    BackwardJump = 2, // 向后跳（> 阈值）
  };

  explicit ClockMonitor(uint64_t jump_threshold_ns = 1'000'000'000ULL) noexcept
      : threshold_ns_(jump_threshold_ns) {}

  [[nodiscard]] Verdict observe(uint64_t now_ns) noexcept {
    if (!has_last_) {
      last_ns_ = now_ns;
      has_last_ = true;
      return Verdict::Normal;
    }
    Verdict v = Verdict::Normal;
    if (now_ns >= last_ns_) {
      if (now_ns - last_ns_ > threshold_ns_) v = Verdict::ForwardJump;
    } else {
      if (last_ns_ - now_ns > threshold_ns_) v = Verdict::BackwardJump;
    }
    last_ns_ = now_ns;
    return v;
  }

private:
  uint64_t threshold_ns_;
  uint64_t last_ns_ = 0;
  bool has_last_ = false;
};

} // namespace ilrm::time
