// 进程内有界队列测试（B2 数据面：背压 + 丢弃，FR-FLOW-02）
#include "ilrm/node/sample_queue.hpp"
#include <gtest/gtest.h>

using namespace ilrm;
using namespace ilrm::node;

TEST(ILRM, sample_queue_push_pop) {
  SampleQueue::Config cfg;
  cfg.max_entries = 2;
  cfg.max_bytes = 1024;
  SampleQueue q(cfg);
  Sample a; a.point_id = 1; a.sequence = 1;
  Sample b; b.point_id = 2; b.sequence = 2;
  Sample c; c.point_id = 3; c.sequence = 3;
  EXPECT_TRUE(q.push(a));
  EXPECT_TRUE(q.push(b));
  EXPECT_TRUE(q.push(c));              // 满：丢最老（a），c 入队
  EXPECT_EQ(q.size(), 2u);
  EXPECT_EQ(q.dropped(), 1u);
  Sample out;
  EXPECT_TRUE(q.try_pop(out));
  EXPECT_EQ(out.point_id, 2u);    // a 被丢弃，队首是 b
}

TEST(ILRM, sample_queue_try_pop_empty) {
  SampleQueue q(SampleQueue::Config{});
  Sample out;
  EXPECT_TRUE(!q.try_pop(out));
}

TEST(ILRM, sample_queue_byte_budget) {
  SampleQueue::Config cfg;
  cfg.max_entries = 1000;
  cfg.max_bytes = sizeof(Sample) * 2;
  SampleQueue q(cfg);
  Sample a; a.point_id = 1;
  Sample b; b.point_id = 2;
  Sample s3; s3.point_id = 3;
  EXPECT_TRUE(q.push(a));
  EXPECT_TRUE(q.push(b));
  EXPECT_TRUE(q.push(s3));             // 超字节预算：丢最老 a，s3 入队
  EXPECT_EQ(q.dropped(), 1u);
}
