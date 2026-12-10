#pragma once
// 归一化量程换算（normalize 模块「量程」）：原始值 → 工程值的线性缩放（如 4-20mA → 0-100%），
// 以及反向换算。纯逻辑，可单测。
#include <string>

namespace ilrm::normalize {

struct ScaleConfig {
  double raw_low = 0.0;   // 原始量程下界（如 4mA）
  double raw_high = 100.0; // 原始量程上界（如 20mA）
  double eng_low = 0.0;    // 工程量程下界（如 0%）
  double eng_high = 100.0; // 工程量程上界（如 100%）
  std::string unit;        // 工程单位
};

// 原始值 → 工程值（线性）
inline double scale(double raw, const ScaleConfig& c) noexcept {
  const double raw_span = c.raw_high - c.raw_low;
  if (raw_span == 0.0) return c.eng_low;
  const double ratio = (raw - c.raw_low) / raw_span;
  return c.eng_low + ratio * (c.eng_high - c.eng_low);
}

// 工程值 → 原始值（反向）
inline double unscale(double eng, const ScaleConfig& c) noexcept {
  const double eng_span = c.eng_high - c.eng_low;
  if (eng_span == 0.0) return c.raw_low;
  const double ratio = (eng - c.eng_low) / eng_span;
  return c.raw_low + ratio * (c.raw_high - c.raw_low);
}

} // namespace ilrm::normalize
