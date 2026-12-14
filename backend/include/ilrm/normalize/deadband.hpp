#pragma once
#include <cstdint>

namespace ilrm::normalize {

// 发布死区 / 限速（FR-FLOW-01）：绝对死区、相对量程死区、最小发布间隔、最大沉默间隔（心跳）。
// 纯逻辑，时间由调用方注入。
struct DeadbandConfig {
  double absolute = 0.0;              // 绝对死区（与 last 的绝对差阈值）
  double relative_fraction = 0.0;     // 相对量程死区（比例，×span 得阈值）
  double span = 1.0;                  // 量程（用于相对死区）
  uint64_t min_publish_interval_ns = 0; // 最小发布间隔（限速），0 = 不限
  uint64_t max_silence_interval_ns = 0; // 最大沉默间隔（心跳），0 = 不启用
};

class Deadband {
public:
  Deadband() noexcept = default;  // 默认构造（用于容器）
  explicit Deadband(DeadbandConfig cfg) noexcept : cfg_(cfg) {}

  // 是否应发布该值。first 表示首次样本（必须发布）。
  [[nodiscard]] bool should_publish(double value, uint64_t now_ns, bool first = false) noexcept;

  [[nodiscard]] double threshold() const noexcept {
    return cfg_.absolute + cfg_.relative_fraction * cfg_.span;
  }

private:
  DeadbandConfig cfg_;
  double last_published_ = 0.0;
  uint64_t last_published_ns_ = 0;
  bool has_last_ = false;
};

} // namespace ilrm::normalize
