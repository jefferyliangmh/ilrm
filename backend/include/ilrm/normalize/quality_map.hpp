#pragma once
#include <cstdint>

#include "ilrm/common/quality.hpp"

namespace ilrm::normalize {

// 质量映射输入：适配器原始状态 + 归一化过程中的判定（FR-QUAL-01/02）。
struct QualityInput {
  uint32_t opcua_status = 0;       // 原始 OPC UA StatusCode（非 OPC UA 来源给 0 → Bad）
  bool session_connected = true;   // 会话是否连通
  bool conversion_ok = true;       // 类型转换是否成功
  bool value_in_range = true;      // 是否在工程“不可能量程”内
  bool source_time_present = false;
  bool source_time_required = false; // 策略：源时间缺失是否要求降级
  bool substituted = false;          // 是否为替代值
};

// 规则（FR-QUAL-02 不得标 Good）：会话断开、转换失败、超不可能量程、源时间缺失且策略要求降级、替代值。
// 其余按 OPC UA Severity 映射；若原本 Good 但源时间缺失且要求降级 → Uncertain。
[[nodiscard]] Quality map_quality(const QualityInput& in) noexcept;

} // namespace ilrm::normalize
