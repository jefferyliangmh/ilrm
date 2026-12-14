// 存储转发 spool 测试（FR-FLOW-02/04、SRS 17.3 幂等补传）。
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "ilrm/common/sample.hpp"
#include "ilrm/dedup/dedup.hpp"
#include "ilrm/spool/sample_record.hpp"
#include "ilrm/spool/spool.hpp"
#include <gtest/gtest.h>

using namespace ilrm;
using namespace ilrm::spool;
using namespace ilrm::dedup;

static Sample mk(uint64_t pid, uint64_t seq, double v) {
  Sample s;
  s.point_id = pid;
  s.ingress_ts_ns = seq * 1'000'000'000ULL;
  s.source_ts_ns = seq * 1'000'000'000ULL;
  s.quality = static_cast<uint8_t>(Quality::Good);
  s.value_type = static_cast<uint8_t>(ValueType::Double);
  s.value_double = v;
  s.sequence = seq;
  return s;
}

static const size_t kRec = 8 + sizeof(Sample);

TEST(ILRM, record_roundtrip) {
  Sample s = mk(1, 5, 98.5);
  std::string bytes = encode_record(s);
  EXPECT_EQ(bytes.size(), kRec);
  Sample d;
  EXPECT_TRUE(decode_record(bytes, d));
  EXPECT_EQ(d.point_id, static_cast<uint64_t>(1));
  EXPECT_EQ(d.sequence, static_cast<uint64_t>(5));
  EXPECT_NEAR(d.value_double, 98.5, 1e-9);
}

TEST(ILRM, record_corruption_detected) {
  Sample s = mk(1, 5, 98.5);
  std::string bytes = encode_record(s);
  bytes[bytes.size() - 1] ^= 0xff; // 翻转最后一个字节（值）
  Sample d;
  EXPECT_TRUE(!decode_record(bytes, d)); // checksum 不匹配
}

TEST(ILRM, record_bad_magic_detected) {
  Sample s = mk(1, 5, 98.5);
  std::string bytes = encode_record(s);
  bytes[0] = 0; // 破坏 magic
  Sample d;
  EXPECT_TRUE(!decode_record(bytes, d));
}

TEST(ILRM, spool_bounded_drops_reconstructible_first) {
  Spool::Config c;
  c.max_bytes = 2 * kRec; // 只容 2 条
  Spool sp(c);

  EXPECT_TRUE(sp.append(mk(1, 1, 1.0), DropPriority::Reconstructible));
  EXPECT_TRUE(sp.append(mk(1, 2, 2.0), DropPriority::Normal));
  // 满；追加 Normal → 应丢弃 Reconstructible(seq=1)
  EXPECT_TRUE(sp.append(mk(1, 3, 3.0), DropPriority::Normal));
  EXPECT_EQ(sp.size(), static_cast<size_t>(2));
  EXPECT_EQ(sp.dropped(), static_cast<uint64_t>(1));

  // 回放：应剩 seq=2 和 seq=3（seq=1 被丢弃）
  std::vector<uint64_t> seqs;
  sp.replay([&](const Sample& s) { seqs.push_back(s.sequence); });
  EXPECT_EQ(seqs.size(), static_cast<size_t>(2));
  EXPECT_EQ(seqs[0], static_cast<uint64_t>(2));
  EXPECT_EQ(seqs[1], static_cast<uint64_t>(3));
}

TEST(ILRM, spool_never_drops_critical) {
  Spool::Config c;
  c.max_bytes = kRec; // 只容 1 条
  Spool sp(c);
  EXPECT_TRUE(sp.append(mk(1, 1, 1.0), DropPriority::Critical));
  // 追加第二条（Normal），满且无 Reconstructible/Normal 可丢 → 拒绝
  EXPECT_TRUE(!sp.append(mk(1, 2, 2.0), DropPriority::Normal));
  EXPECT_EQ(sp.size(), static_cast<size_t>(1));
}

TEST(ILRM, spool_replay_is_idempotent_with_dedup) {
  Spool::Config c;
  c.max_bytes = 1000;
  Spool sp(c);
  sp.append(mk(1, 1, 1.0));
  sp.append(mk(1, 2, 2.0));
  sp.append(mk(1, 3, 3.0));

  // 幂等：两次回放，SequenceDedup 去重后只接受一次
  SequenceDedup dedup;
  int accepted = 0;
  sp.replay([&](const Sample& s) { if (dedup.accept(s.sequence)) ++accepted; });
  sp.replay([&](const Sample& s) { if (dedup.accept(s.sequence)) ++accepted; });
  EXPECT_EQ(accepted, 3);
}

TEST(ILRM, spool_save_load_roundtrip) {
  const std::string path = "spool_test.bin";
  {
    Spool::Config c;
    c.max_bytes = 10000;
    Spool sp(c);
    EXPECT_TRUE(sp.append(mk(1, 1, 1.0)));
    EXPECT_TRUE(sp.append(mk(2, 2, 2.0)));
    EXPECT_TRUE(sp.save(path));
  }
  {
    Spool::Config c;
    c.max_bytes = 10000;
    Spool sp(c);
    EXPECT_TRUE(sp.load(path));
    EXPECT_EQ(sp.size(), static_cast<size_t>(2));
    std::vector<uint64_t> ids;
    sp.replay([&](const Sample& s) { ids.push_back(s.point_id); });
    EXPECT_EQ(ids.size(), static_cast<size_t>(2));
    EXPECT_EQ(ids[0], static_cast<uint64_t>(1));
    EXPECT_EQ(ids[1], static_cast<uint64_t>(2));
  }
  std::remove(path.c_str());
}

TEST(ILRM, spool_load_tolerates_truncated_tail) {
  const std::string path = "spool_test_trunc.bin";
  {
    Spool::Config c; c.max_bytes = 10000;
    Spool sp(c);
    EXPECT_TRUE(sp.append(mk(1, 1, 1.0)));
    EXPECT_TRUE(sp.append(mk(2, 2, 2.0)));
    sp.save(path);
  }
  // 截断尾部一半，模拟崩溃半写
  {
    std::ifstream f(path, std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    std::ofstream o(path, std::ios::binary | std::ios::trunc);
    o.write(all.data(), static_cast<std::streamsize>(all.size() - kRec / 2));
    o.close();
  }
  {
    Spool::Config c; c.max_bytes = 10000;
    Spool sp(c);
    EXPECT_TRUE(sp.load(path));
    EXPECT_EQ(sp.size(), static_cast<size_t>(1)); // 只剩完整的第一条
  }
  std::remove(path.c_str());
}
