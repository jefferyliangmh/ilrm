#pragma once
#include <cstdint>
#include <vector>

#include "ilrm/common/sample.hpp"

namespace ilrm::sim {

// 点描述（演示/联调用正弦信号参数）
struct PointSpec {
  uint64_t point_id = 0;
  ValueType type = ValueType::Double;
  double base = 0.0;        // 基准值
  double amplitude = 0.0;   // 幅度
  double period_s = 60.0;   // 周期（秒）
  double noise = 0.0;       // 噪声幅度（确定性伪随机）
};

struct SimConfig {
  uint64_t interval_ns = 1'000'000'000ULL; // 采样间隔（默认 1 s）
  uint64_t base_time_ns = 0;               // 起始时间戳（默认 0=可重复；联调可设墙钟时间）
  std::vector<PointSpec> points;
};

// 确定性样本流生成器（FR-ENG-04 仿真器：可重复、携带质量标记）。
class Simulator {
public:
  explicit Simulator(SimConfig cfg) : cfg_(std::move(cfg)), now_ns_(cfg_.base_time_ns) {}

  // 推进一个采样周期，返回全部点样本（sequence 每点单调、全局递增）。
  [[nodiscard]] std::vector<Sample> step();

  void reset() noexcept { now_ns_ = cfg_.base_time_ns; seq_ = 0; state_ = 0x12345678u; }

private:
  [[nodiscard]] double next_noise_unit() noexcept; // 确定性 [-1,1] 伪随机（LCG）

  SimConfig cfg_;
  uint64_t now_ns_ = 0;
  uint64_t seq_ = 0;
  uint32_t state_ = 0x12345678u;
};

} // namespace ilrm::sim
