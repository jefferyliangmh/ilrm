#include "ilrm/sim/simulator.hpp"

#include <cmath>

namespace ilrm::sim {

double Simulator::next_noise_unit() noexcept {
  // LCG：确定性伪随机，范围 [0,1)
  state_ = state_ * 1664525u + 1013904223u;
  const double u = static_cast<double>(state_) / 4294967296.0;
  return u * 2.0 - 1.0; // [-1,1]
}

std::vector<Sample> Simulator::step() {
  now_ns_ += cfg_.interval_ns;
  const double t_s = static_cast<double>(now_ns_) / 1'000'000'000.0;

  std::vector<Sample> out;
  out.reserve(cfg_.points.size());
  for (const auto& p : cfg_.points) {
    Sample s;
    s.point_id = p.point_id;
    s.ingress_ts_ns = now_ns_;
    s.source_ts_ns = now_ns_; // 仿真器提供源时间
    s.time_valid = 1;
    s.quality = static_cast<uint8_t>(Quality::Good);
    s.value_type = static_cast<uint8_t>(p.type);
    s.sequence = ++seq_;

    const double signal = p.base +
                          p.amplitude * std::sin(2.0 * 3.141592653589793 * t_s / p.period_s) +
                          p.noise * next_noise_unit();

    switch (p.type) {
      case ValueType::Double: s.value_double = std::round(signal * 1000.0) / 1000.0; break; // 3 位小数
      case ValueType::Int64: s.value_int = static_cast<int64_t>(std::llround(signal)); break;
      case ValueType::Bool: s.value_bool = signal > 0.0 ? 1 : 0; break;
      case ValueType::Enum: s.value_enum = static_cast<int32_t>(std::llround(signal)); break;
    }
    out.push_back(s);
  }
  return out;
}

} // namespace ilrm::sim
