#pragma once
// 证书到期检查（FR-SEC-05）：给定证书 notAfter（纳秒）与当前时间，计算剩余天数与报警级别。
// 纯逻辑，可单测；证书解析（X.509/PEM）在集成层用 OpenSSL，此处只做到期判定。
#include <cstdint>

namespace ilrm::security {

inline constexpr uint64_t kDayNs = 86400ULL * 1'000'000'000ULL;

// 剩余天数：正=剩余（向下取整），负=已过期天数（向上取整，刚过期=-1）
inline int64_t expiry_days(uint64_t not_after_ns, uint64_t now_ns) noexcept {
  if (not_after_ns <= now_ns) {
    const uint64_t expired = now_ns - not_after_ns;
    return -static_cast<int64_t>((expired + kDayNs - 1) / kDayNs);
  }
  return static_cast<int64_t>((not_after_ns - now_ns) / kDayNs);
}

// 到期报警：剩余天数 <= 阈值 → true
inline bool expiry_alarm(uint64_t not_after_ns, uint64_t now_ns, uint64_t warn_days) noexcept {
  return not_after_ns <= now_ns + warn_days * kDayNs;
}

// 报警级别：0=正常，1=已过期，2=即将到期（剩余 <= warn_days）
inline int expiry_level(uint64_t not_after_ns, uint64_t now_ns, uint64_t warn_days) noexcept {
  if (not_after_ns <= now_ns) return 1;
  if (not_after_ns <= now_ns + warn_days * kDayNs) return 2;
  return 0;
}

} // namespace ilrm::security
