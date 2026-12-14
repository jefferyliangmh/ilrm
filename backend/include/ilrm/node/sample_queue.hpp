#pragma once
// 进程内有界队列（B2 数据面）：线程安全 MPMC，字节预算 + 满则丢最老（FR-FLOW-02）。
// Sample 平凡可复制（≤128 字节），直接存值，节点内零序列化。
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>

#include "ilrm/common/sample.hpp"

namespace ilrm::node {

class SampleQueue {
public:
  struct Config {
    size_t max_entries = 100000;           // 条数上限
    size_t max_bytes = 64 * 1024 * 1024;   // 字节预算（默认 64 MiB）
  };

  explicit SampleQueue(Config cfg) : cfg_(cfg) {}

  // 入队：满则丢最老一条（有界队列，先入先丢），返回是否入队成功（仅完全满且空队列时失败）
  bool push(const Sample& s) {
    std::lock_guard<std::mutex> lk(mu_);
    while (entries_.size() >= cfg_.max_entries || total_bytes_ + sizeof(Sample) > cfg_.max_bytes) {
      if (entries_.empty()) { ++dropped_; return false; }
      entries_.pop_front();
      total_bytes_ -= sizeof(Sample);
      ++dropped_;
    }
    entries_.push_back(s);
    total_bytes_ += sizeof(Sample);
    cv_.notify_one();
    return true;
  }

  // 阻塞取出（消费者等待）
  bool pop(Sample& out) {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [this] { return !entries_.empty(); });
    out = entries_.front();
    entries_.pop_front();
    total_bytes_ -= sizeof(Sample);
    return true;
  }

  // 非阻塞取出
  bool try_pop(Sample& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (entries_.empty()) return false;
    out = entries_.front();
    entries_.pop_front();
    total_bytes_ -= sizeof(Sample);
    return true;
  }

  [[nodiscard]] size_t size() const { std::lock_guard<std::mutex> lk(mu_); return entries_.size(); }
  [[nodiscard]] uint64_t dropped() const { std::lock_guard<std::mutex> lk(mu_); return dropped_; }

private:
  Config cfg_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::deque<Sample> entries_;
  uint64_t total_bytes_ = 0;
  uint64_t dropped_ = 0;
};

} // namespace ilrm::node
