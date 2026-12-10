#pragma once
// 演示点工厂与命名（联调用）：生成数百点（模拟量 + 数字量），统一 "p<id>" 命名，
// 使 uns-edge / hist-writer / gateway 三方一致映射（生产由 NBIRTH alias 绑定替代）。
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "ilrm/sim/simulator.hpp"

namespace ilrm::sim {

// 点命名：p + 4 位零填充 id（p0001..p9999）
inline std::string point_name(uint64_t id) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "p%04llu", static_cast<unsigned long long>(id));
  return buf;
}

// 名称 → 点 ID（解析 "p<id>"；非该格式返回 0）
inline uint64_t point_id_of(const std::string& name) {
  if (name.size() > 1 && name[0] == 'p') {
    try { return std::stoull(name.substr(1)); } catch (...) { return 0; }
  }
  return 0;
}

// 点单位（演示目录；生产由点表/标签库提供）。数字量（每第 5 个）无单位。
inline std::string point_unit(uint64_t id) {
  if (id % 5 == 0) return "";
  static const char* kUnits[] = {"℃", "kPa", "%", "rpm", "m³/h", "MPa", "bar", "A", "V", "Hz"};
  return kUnits[(id - 1) % 10];
}

// 生成 n 个演示点：每第 5 个为数字量（bool），其余为模拟量（double）
inline std::vector<PointSpec> make_demo_points(int n) {
  std::vector<PointSpec> points;
  points.reserve(static_cast<size_t>(n));
  for (int i = 1; i <= n; i++) {
    PointSpec p;
    p.point_id = static_cast<uint64_t>(i);
    if (i % 5 == 0) {
      p.type = ValueType::Bool;
      p.base = 0.0;
      p.amplitude = 1.0;
      p.period_s = 8.0 + static_cast<double>(i % 7) * 3.0;
    } else {
      p.type = ValueType::Double;
      p.base = 30.0 + static_cast<double>(i % 12) * 8.0;
      p.amplitude = 8.0 + static_cast<double>(i % 17) * 1.5;
      p.period_s = 5.0 + static_cast<double>(i % 20);
      p.noise = 0.4;
    }
    points.push_back(p);
  }
  return points;
}

} // namespace ilrm::sim
