#pragma once
#include <cstdint>
#include <unordered_set>

namespace ilrm::dedup {

// 样本去重（SRS 17.3 / FR-HIST）：按每点单调 sequence 去重，严格递增才接受。
class SequenceDedup {
public:
  void reset() noexcept { has_ = false; last_seq_ = 0; }
  // true = 接受（新样本）；false = 重复或乱序，丢弃。
  [[nodiscard]] bool accept(uint64_t seq) noexcept {
    if (has_ && seq <= last_seq_) return false;
    last_seq_ = seq;
    has_ = true;
    return true;
  }

private:
  bool has_ = false;
  uint64_t last_seq_ = 0;
};

// 报警幂等键（FR-ALARM-07 / 附录 B.4）：报警标识 + 进入活动态的源时间。
// 补传/重放命中已处理键时跳过，避免再次进入未确认、避免已确认被打回。
struct AlarmKey {
  uint64_t alarm_id = 0;
  uint64_t activation_source_ts_ns = 0; // 0 = 使用入口时间（无源时间）
  bool operator==(const AlarmKey& o) const noexcept {
    return alarm_id == o.alarm_id && activation_source_ts_ns == o.activation_source_ts_ns;
  }
};

struct AlarmKeyHash {
  std::size_t operator()(const AlarmKey& k) const noexcept {
    const uint64_t h = (k.alarm_id * 0x9E3779B97F4A7C15ULL) ^ k.activation_source_ts_ns;
    return static_cast<std::size_t>(h ^ (h >> 32u));
  }
};

class AlarmIdempotency {
public:
  // true = 首次见到（需处理）；false = 已处理过（幂等跳过）。
  [[nodiscard]] bool should_process(const AlarmKey& key) {
    return seen_.insert(key).second;
  }
  [[nodiscard]] std::size_t size() const noexcept { return seen_.size(); }

private:
  std::unordered_set<AlarmKey, AlarmKeyHash> seen_;
};

} // namespace ilrm::dedup
