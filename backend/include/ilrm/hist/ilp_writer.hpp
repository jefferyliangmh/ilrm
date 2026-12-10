#pragma once
#include <cstdint>
#include <string>

#include "ilrm/common/sample.hpp"

namespace ilrm::hist {

// 批量缓冲 ILP 写入器：达到行数/字节/时间阈值才经 TCP 刷到 QuestDB ILP 端口（默认 9009）。
// 热路径禁止逐行同步刷（SRS 17.4）；批量检查点才 fsync 由 QuestDB 服务端策略决定。
class IlpWriter {
public:
  struct Config {
    std::string host = "127.0.0.1";
    uint16_t port = 9009;                     // QuestDB ILP TCP 端口
    std::size_t max_lines = 4096;             // 行数阈值
    std::size_t max_bytes = 256 * 1024;       // 字节阈值
    uint64_t max_age_ns = 1'000'000'000ULL;   // 时间阈值（1 s）
  };

  explicit IlpWriter(Config cfg) : cfg_(std::move(cfg)) {}
  ~IlpWriter();
  IlpWriter(const IlpWriter&) = delete;
  IlpWriter& operator=(const IlpWriter&) = delete;

  bool connect();             // 建立/重建 TCP 连接（幂等）
  void close();
  void write(const Sample& s);  // 追加一行（可能触发 flush）
  void flush();                 // 显式刷

  [[nodiscard]] uint64_t written() const noexcept { return written_; }
  [[nodiscard]] uint64_t dropped() const noexcept { return dropped_; }
  [[nodiscard]] bool is_open() const noexcept { return fd_ >= 0; } // 供 spool 判断 QuestDB 是否可达

private:
  bool send(const std::string& payload);

  Config cfg_;
  int fd_ = -1;
  std::string buf_;
  std::size_t line_count_ = 0;
  uint64_t last_flush_ns_ = 0;
  uint64_t written_ = 0;
  uint64_t dropped_ = 0;
};

} // namespace ilrm::hist
