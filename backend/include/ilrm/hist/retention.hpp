#pragma once
// 数据保留策略（FR-HIST/容量）：按年龄分层（原始 1s → 1min → 1h → 1d 聚合），
// 决定样本应落入的降采样层级与是否可删除。纯逻辑，可单测；QuestDB SAMPLE BY 执行在集成层。
#include <cstdint>

namespace ilrm::hist {

struct RetentionPolicy {
  uint64_t raw_days = 7;      // 原始 1s 保留 7 天
  uint64_t minute_days = 30;  // 1min 聚合保留 30 天
  uint64_t hour_days = 365;   // 1h 聚合保留 365 天
  // 1d 聚合永久保留
};

enum class Tier { Raw, Minute, Hour, Day };

// 给定样本年龄（天），返回应落入的降采样层级
inline Tier tier_of(uint64_t age_days, const RetentionPolicy& p) noexcept {
  if (age_days <= p.raw_days) return Tier::Raw;
  if (age_days <= p.minute_days) return Tier::Minute;
  if (age_days <= p.hour_days) return Tier::Hour;
  return Tier::Day;
}

// 原始样本是否已过 raw_days（需降采样到分钟级）
inline bool raw_expired(uint64_t age_days, const RetentionPolicy& p) noexcept {
  return age_days > p.raw_days;
}

// 是否可物理删除（超过 hour_days，仅保留 1d 聚合）
inline bool should_delete(uint64_t age_days, const RetentionPolicy& p) noexcept {
  return age_days > p.hour_days;
}

// FR-HIST-03：降采样桶内 Good 与非 Good 分开计数；桶含 Bad 不标全 Good。
// 聚合值：Good 均值优先，否则最后值；聚合质量：全 Good 才 Good，否则 Uncertain/Bad。
struct BucketAgg {
  uint64_t good_count = 0;
  uint64_t nongood_count = 0;
  double good_sum = 0.0;
  double last_value = 0.0;
  int overall_quality = 2;  // 2=Good 1=Uncertain 0=Bad
  bool has = false;

  void add(double value, int quality) noexcept {
    has = true;
    if (quality == 2) { good_count++; good_sum += value; }
    else { nongood_count++; overall_quality = (quality == 1 && overall_quality == 2) ? 1 : 0; }
    last_value = value;
  }
  // 聚合值：Good 均值优先，否则最后值
  [[nodiscard]] double value() const noexcept { return good_count ? good_sum / good_count : last_value; }
  // 聚合质量：全 Good 才 Good
  [[nodiscard]] int quality() const noexcept { return overall_quality; }
};

} // namespace ilrm::hist
