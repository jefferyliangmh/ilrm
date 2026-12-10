#pragma once
// 有界磁盘队列（存储转发 spool）：满则按 FR-FLOW-02 丢弃、恢复后按序幂等补传。
// 纯逻辑（内存队列），磁盘持久化由 save/load 提供；幂等去重由调用方 SequenceDedup 保证（SRS 17.3）。
#include <cstdint>
#include <deque>
#include <fstream>
#include <string>

#include "ilrm/common/sample.hpp"
#include "ilrm/spool/sample_record.hpp"

namespace ilrm::spool {

// 丢弃优先级（FR-FLOW-02：可重建周期采样先丢，其次普通实时，Critical 不可丢）
enum class DropPriority : uint8_t {
  Reconstructible = 0, // 可重建的周期采样（下次采样可重建）
  Normal = 1,          // 普通实时采样
  Critical = 2,        // 不可丢弃（报警/审计/BIRTH 等——本类仅承载样本，预留）
};

class Spool {
public:
  struct Config {
    size_t max_bytes = 64 * 1024 * 1024; // 磁盘预算（默认 64 MiB）
    size_t max_entries = 0;              // 条数上限（0 = 不限）
  };

  explicit Spool(Config cfg) : cfg_(cfg) {}

  // 追加；满则按优先级丢弃（先 Reconstructible，再 Normal；只剩 Critical 则拒绝）
  [[nodiscard]] bool append(const Sample& s, DropPriority prio = DropPriority::Normal) {
    const std::string bytes = encode_record(s);
    const size_t need = bytes.size();
    while (!entries_.empty() && would_exceed(need)) {
      if (!drop_one(prio)) { ++dropped_; return false; }
    }
    if (would_exceed(need)) { ++dropped_; return false; }
    entries_.push_back({bytes, prio});
    total_bytes_ += need;
    return true;
  }

  // 按序回放全部记录
  template <typename Fn>
  void replay(Fn&& fn) const {
    for (const auto& e : entries_) {
      Sample s;
      if (decode_record(e.bytes, s)) fn(s);
    }
  }

  // 补传排空：逐条弹出并交给 sink，sink 返回 false 时停止（保留剩余，下次续传）
  template <typename Fn>
  size_t drain(Fn&& fn) {
    size_t n = 0;
    while (!entries_.empty()) {
      const std::string bytes = entries_.front().bytes;
      Sample s;
      if (!decode_record(bytes, s)) { erase(entries_.begin()); continue; }
      if (!fn(s)) break;
      erase(entries_.begin());
      ++n;
    }
    return n;
  }

  void clear() { entries_.clear(); total_bytes_ = 0; }

  // 持久化：追加式写文件（崩溃残留的半写记录在 load 时被校验丢弃）
  bool save(const std::string& path) const {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    for (const auto& e : entries_) f.write(e.bytes.data(), static_cast<std::streamsize>(e.bytes.size()));
    return static_cast<bool>(f);
  }

  // 加载（容忍尾部半写：逐条解码，失败即停）
  bool load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    clear();
    const size_t rec_size = 8 + sizeof(Sample);
    std::string buf(rec_size, '\0');
    while (f.read(buf.data(), static_cast<std::streamsize>(rec_size))) {
      Sample s;
      if (decode_record(buf, s)) {
        entries_.push_back({buf, DropPriority::Normal}); // 持久化后优先级保守按 Normal
        total_bytes_ += rec_size;
      } else {
        break; // 尾部半写/损坏：截断
      }
    }
    return true;
  }

  [[nodiscard]] size_t size() const noexcept { return entries_.size(); }
  [[nodiscard]] uint64_t bytes() const noexcept { return total_bytes_; }
  [[nodiscard]] uint64_t dropped() const noexcept { return dropped_; }

private:
  struct Entry { std::string bytes; DropPriority prio; };

  [[nodiscard]] bool would_exceed(size_t need) const noexcept {
    if (cfg_.max_entries > 0 && entries_.size() + 1 > cfg_.max_entries) return true;
    return total_bytes_ + need > cfg_.max_bytes;
  }

  // 丢弃一条：优先最老的 Reconstructible，其次最老的 Normal；返回是否丢弃成功
  bool drop_one(DropPriority incoming_prio) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
      if (it->prio == DropPriority::Reconstructible) { erase(it); return true; }
    }
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
      if (it->prio == DropPriority::Normal) { erase(it); return true; }
    }
    (void)incoming_prio;
    return false; // 只剩 Critical，不可丢
  }

  void erase(std::deque<Entry>::iterator it) {
    total_bytes_ -= it->bytes.size();
    entries_.erase(it);
    ++dropped_;
  }

  Config cfg_;
  std::deque<Entry> entries_;
  uint64_t total_bytes_ = 0;
  uint64_t dropped_ = 0;
};

} // namespace ilrm::spool
