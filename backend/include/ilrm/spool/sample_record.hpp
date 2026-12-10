#pragma once
// 样本磁盘日志记录（存储转发 spool 的落盘形态）：magic + FNV-1a 校验 + 平凡可复制 Sample。
// 对应概要设计 §17 容量计算的「磁盘日志形态」与 FR-FLOW-04（本地补传盘）。
#include <cstdint>
#include <cstring>
#include <string>

#include "ilrm/common/sample.hpp"

namespace ilrm::spool {

inline constexpr uint32_t kRecordMagic = 0x52494C4Du; // "MLIR"

// FNV-1a 32 位校验（简单、无外部依赖）
inline uint32_t fnv1a(const uint8_t* data, size_t n) noexcept {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; i++) {
    h ^= data[i];
    h *= 16777619u;
  }
  return h;
}

// 编码样本为固定长度磁盘记录：[magic 4B][checksum 4B][Sample sizeof(Sample)B]
inline std::string encode_record(const Sample& s) {
  std::string out;
  out.reserve(8 + sizeof(Sample));
  const uint32_t magic = kRecordMagic;
  const uint32_t checksum = fnv1a(reinterpret_cast<const uint8_t*>(&s), sizeof(Sample));
  out.append(reinterpret_cast<const char*>(&magic), 4);
  out.append(reinterpret_cast<const char*>(&checksum), 4);
  out.append(reinterpret_cast<const char*>(&s), sizeof(Sample));
  return out;
}

// 解码并校验（magic + checksum；任一不匹配返回 false，用于识别尾部半写/损坏）
inline bool decode_record(const std::string& bytes, Sample& s) noexcept {
  if (bytes.size() != 8 + sizeof(Sample)) return false;
  uint32_t magic = 0, checksum = 0;
  std::memcpy(&magic, bytes.data(), 4);
  std::memcpy(&checksum, bytes.data() + 4, 4);
  if (magic != kRecordMagic) return false;
  std::memcpy(&s, bytes.data() + 8, sizeof(Sample));
  const uint32_t actual = fnv1a(reinterpret_cast<const uint8_t*>(&s), sizeof(Sample));
  return actual == checksum;
}

} // namespace ilrm::spool
