#pragma once
#include <cstdint>

namespace ilrm {

// 时间约定（FR-TIME）：UTC，64 位纳秒槽位。0 表示“源时间缺失”。
inline constexpr uint64_t kNullTs = 0;

[[nodiscard]] constexpr uint64_t us_to_ns(uint64_t us) noexcept { return us * 1000ULL; }
[[nodiscard]] constexpr uint64_t ms_to_ns(uint64_t ms) noexcept { return ms * 1'000'000ULL; }
[[nodiscard]] constexpr uint64_t s_to_ns(uint64_t s) noexcept { return s * 1'000'000'000ULL; }

} // namespace ilrm
