#include "ilrm/normalize/quality_map.hpp"

namespace ilrm::normalize {

Quality map_quality(const QualityInput& in) noexcept {
  if (!in.session_connected) return Quality::Bad;
  if (!in.conversion_ok) return Quality::Bad;
  if (!in.value_in_range) return Quality::Bad;
  if (in.substituted) return Quality::Bad;

  Quality q = severity_to_quality(severity_of(in.opcua_status));
  // 非 OPC UA 来源（status_code=0 → severity=Good）但源时间策略要求降级时仍按规则处理。
  if (in.source_time_required && !in.source_time_present && q == Quality::Good) {
    return Quality::Uncertain;
  }
  return q;
}

} // namespace ilrm::normalize
