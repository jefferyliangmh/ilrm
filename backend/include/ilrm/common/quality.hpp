#pragma once
#include <cstdint>

namespace ilrm {

// 三级质量（FR-QUAL-01）。保留原始 OPC UA StatusCode 于 Sample::status_code。
enum class Quality : uint8_t {
  Bad = 0,
  Uncertain = 1,
  Good = 2,
};

// OPC UA StatusCode 位布局（Part 4 §7.33）：
//   bits 31:30   Severity（00=Good 01=Uncertain 10=Bad 11=Bad）
//   bits 29:16   SubCode
//   bit  15      StructureChanged
//   bit  14      SemanticsChanged
//   bits 13:0    InfoBits
enum class OPCUASeverity : uint8_t {
  Good = 0,
  Uncertain = 1,
  Bad = 2,
  BadSub = 3, // 未定义，按 Bad 处理
};

[[nodiscard]] inline OPCUASeverity severity_of(uint32_t status_code) noexcept {
  return static_cast<OPCUASeverity>((status_code >> 30u) & 0x3u);
}

[[nodiscard]] inline Quality severity_to_quality(OPCUASeverity s) noexcept {
  switch (s) {
    case OPCUASeverity::Good: return Quality::Good;
    case OPCUASeverity::Uncertain: return Quality::Uncertain;
    case OPCUASeverity::Bad:
    case OPCUASeverity::BadSub: return Quality::Bad;
  }
  return Quality::Bad;
}

[[nodiscard]] inline const char* quality_name(Quality q) noexcept {
  switch (q) {
    case Quality::Good: return "GOOD";
    case Quality::Uncertain: return "UNCERTAIN";
    case Quality::Bad: return "BAD";
  }
  return "?";
}

} // namespace ilrm
