#pragma once
// 审计日志（FR-SEC-01 不可否认）：固定布局事件 + 全局单调序号 + 校验，有界环形缓冲 + 追加式文件持久化。
// 纯逻辑（无外部依赖），可单测。篡改链（哈希链）为生产加固项，此处以「序号 + 校验 + 追加式」保证基础不可否认。
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <string>
#include <vector>

namespace ilrm::audit {

// 审计动作类型
enum class Action : uint16_t {
  Login = 1, Logout = 2, AlarmAck = 3, AlarmShelve = 4, AlarmUnShelve = 5,
  AlarmOos = 6, ConfigChange = 7, Query = 8, Export = 9,
};

// 审计结果
enum class Result : uint8_t { Success = 0, Denied = 1, Failure = 2 };

// 审计事件（固定布局，平凡可复制，≤64B）
struct AuditEvent {
  uint64_t ts_ns = 0;       // 事件时间（纳秒）
  uint64_t seq = 0;         // 全局单调序号
  uint32_t actor_id = 0;    // 操作者（用户/服务 ID）
  uint16_t action = 0;
  uint32_t resource = 0;    // 资源 ID（点/报警/配置）
  uint8_t result = 0;
  uint8_t reserved[7] = {0};
};

inline constexpr uint32_t kAuditMagic = 0x41554454u; // "AUDT"

// FNV-1a 32 位
inline uint32_t fnv1a(const uint8_t* d, size_t n) noexcept {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; i++) { h ^= d[i]; h *= 16777619u; }
  return h;
}

// 编码为定长记录：[magic 4B][checksum 4B][AuditEvent]
inline std::string encode(const AuditEvent& e) {
  std::string out;
  out.reserve(8 + sizeof(AuditEvent));
  const uint32_t magic = kAuditMagic;
  const uint32_t csum = fnv1a(reinterpret_cast<const uint8_t*>(&e), sizeof(AuditEvent));
  out.append(reinterpret_cast<const char*>(&magic), 4);
  out.append(reinterpret_cast<const char*>(&csum), 4);
  out.append(reinterpret_cast<const char*>(&e), sizeof(AuditEvent));
  return out;
}

inline bool decode(const std::string& bytes, AuditEvent& e) noexcept {
  if (bytes.size() != 8 + sizeof(AuditEvent)) return false;
  uint32_t magic = 0, csum = 0;
  std::memcpy(&magic, bytes.data(), 4);
  std::memcpy(&csum, bytes.data() + 4, 4);
  if (magic != kAuditMagic) return false;
  std::memcpy(&e, bytes.data() + 8, sizeof(AuditEvent));
  return fnv1a(reinterpret_cast<const uint8_t*>(&e), sizeof(AuditEvent)) == csum;
}

// 审计日志：有界环形缓冲 + 追加式文件
class AuditLog {
public:
  explicit AuditLog(size_t max_entries = 65536) : max_(max_entries) {}

  // 记录并返回分配的单调序号
  uint64_t record(const AuditEvent& e) {
    AuditEvent ev = e;
    ev.seq = next_seq_++;
    buf_.push_back(ev);
    if (buf_.size() > max_) buf_.pop_front(); // 环形：满则丢最旧（生产可外置到 PostgreSQL）
    return ev.seq;
  }

  [[nodiscard]] std::vector<AuditEvent> recent(size_t n) const {
    std::vector<AuditEvent> v;
    const size_t start = buf_.size() > n ? buf_.size() - n : 0;
    for (size_t i = start; i < buf_.size(); i++) v.push_back(buf_[i]);
    return v;
  }

  // 追加式写文件（损坏/半写记录由 decode 校验丢弃）
  bool save(const std::string& path) const {
    std::ofstream f(path, std::ios::binary | std::ios::app);
    if (!f) return false;
    for (const auto& e : buf_) {
      const std::string rec = encode(e);
      f.write(rec.data(), static_cast<std::streamsize>(rec.size()));
    }
    return static_cast<bool>(f);
  }

  bool load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    const size_t rec_size = 8 + sizeof(AuditEvent);
    std::string buf(rec_size, '\0');
    while (f.read(buf.data(), static_cast<std::streamsize>(rec_size))) {
      AuditEvent e;
      if (decode(buf, e)) { buf_.push_back(e); next_seq_ = e.seq + 1; }
      else break; // 尾部半写/损坏：截断
    }
    return true;
  }

  [[nodiscard]] size_t size() const noexcept { return buf_.size(); }
  [[nodiscard]] uint64_t next_seq() const noexcept { return next_seq_; }

private:
  size_t max_;
  std::deque<AuditEvent> buf_;
  uint64_t next_seq_ = 1;
};

} // namespace ilrm::audit
