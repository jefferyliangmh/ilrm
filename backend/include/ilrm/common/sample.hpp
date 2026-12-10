#pragma once
#include <cstdint>
#include <type_traits>

#include "ilrm/common/quality.hpp"

namespace ilrm {

enum class ValueType : uint8_t {
  Bool = 0,
  Int64 = 1,
  Double = 2,
  Enum = 3,
};

// 热路径平凡可复制样本（共享内存 / 队列载荷）。禁止堆容器与指针（SRS §8 数据模型要点）。
// 尺寸 ≤ 128 字节、对齐 8 字节，满足 P-01 测试载荷约束。
struct alignas(8) Sample {
  uint64_t point_id = 0;        // 64 位稳定点 ID
  uint64_t ingress_ts_ns = 0;   // 入口时间，非空
  uint64_t source_ts_ns = 0;    // 源时间，0 = 缺失
  uint8_t  quality = static_cast<uint8_t>(Quality::Bad);
  uint8_t  time_valid = 0;      // 1 = 源时间可信（FR-TIME 时间质量位）
  uint8_t  value_type = static_cast<uint8_t>(ValueType::Double);
  uint8_t  reserved = 0;
  uint32_t status_code = 0;     // 原始 OPC UA StatusCode（无则 0）
  uint64_t sequence = 0;        // 每点单调序列号（补传去重键）
  double   value_double = 0.0;  // 按 value_type 解释其一
  int64_t  value_int = 0;
  uint8_t  value_bool = 0;
  int32_t  value_enum = 0;
};

static_assert(std::is_trivially_copyable_v<Sample>,
              "Sample 必须是平凡可复制（零拷贝数据面）");
static_assert(sizeof(Sample) <= 128, "Sample 必须 ≤ 128 字节");

} // namespace ilrm
