// 审计日志测试（FR-SEC-01 不可否认）。
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "ilrm/audit/audit.hpp"
#include <gtest/gtest.h>

using namespace ilrm::audit;

TEST(ILRM, audit_roundtrip) {
  AuditEvent e;
  e.ts_ns = 123456789;
  e.actor_id = 42;
  e.action = static_cast<uint16_t>(Action::AlarmAck);
  e.resource = 7;
  e.result = static_cast<uint8_t>(Result::Success);
  const std::string bytes = encode(e);
  EXPECT_EQ(bytes.size(), 8 + sizeof(AuditEvent));
  AuditEvent d;
  EXPECT_TRUE(decode(bytes, d));
  EXPECT_EQ(d.actor_id, 42u);
  EXPECT_EQ(d.action, static_cast<uint16_t>(Action::AlarmAck));
  EXPECT_EQ(d.resource, 7u);
}

TEST(ILRM, audit_corruption_detected) {
  AuditEvent e;
  std::string bytes = encode(e);
  bytes[bytes.size() - 1] ^= 0xff;
  AuditEvent d;
  EXPECT_TRUE(!decode(bytes, d));
}

TEST(ILRM, audit_seq_monotonic) {
  AuditLog log(10);
  AuditEvent e;
  log.record(e);
  log.record(e);
  const auto v = log.recent(10);
  EXPECT_EQ(v.size(), 2u);
  EXPECT_EQ(v[0].seq, 1u);
  EXPECT_EQ(v[1].seq, 2u);
}

TEST(ILRM, audit_ring_bounded_drops_oldest) {
  AuditLog log(3);
  AuditEvent e;
  for (int i = 0; i < 5; i++) log.record(e);
  EXPECT_EQ(log.size(), 3u);
  const auto v = log.recent(10);
  EXPECT_EQ(v[0].seq, 3u);
  EXPECT_EQ(v[2].seq, 5u);
}

TEST(ILRM, audit_save_load_roundtrip) {
  const std::string path = "audit_test.bin";
  std::remove(path.c_str());
  {
    AuditLog log(100);
    AuditEvent e;
    e.actor_id = 1;
    log.record(e);
    log.record(e);
    EXPECT_TRUE(log.save(path));
  }
  {
    AuditLog log(100);
    EXPECT_TRUE(log.load(path));
    EXPECT_EQ(log.size(), 2u);
    const auto v = log.recent(2);
    EXPECT_EQ(v[1].actor_id, 1u);
  }
  std::remove(path.c_str());
}

TEST(ILRM, audit_truncated_tail_tolerated) {
  const std::string path = "audit_trunc.bin";
  std::remove(path.c_str());
  {
    AuditLog log(100);
    AuditEvent e;
    log.record(e);
    log.record(e);
    log.save(path);
  }
  {
    std::ifstream f(path, std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    const size_t rec = 8 + sizeof(AuditEvent);
    std::ofstream o(path, std::ios::binary | std::ios::trunc);
    o.write(all.data(), static_cast<std::streamsize>(all.size() - rec / 2));
    o.close();
  }
  {
    AuditLog log(100);
    EXPECT_TRUE(log.load(path));
    EXPECT_EQ(log.size(), 1u);
  }
  std::remove(path.c_str());
}
