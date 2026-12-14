// QuestDB ILP 行格式化测试（概要设计 §11.1）。
#include <string>
#include "ilrm/hist/ilp.hpp"
#include "ilrm/common/sample.hpp"
#include "ilrm/common/timestamp.hpp"
#include <gtest/gtest.h>

using namespace ilrm;
using namespace ilrm::hist;

static Sample mk(ValueType t, uint64_t seq) {
  Sample s;
  s.point_id = 1;
  s.ingress_ts_ns = 1'700'000'000'000'000'000ULL;
  s.source_ts_ns = 1'699'999'999'000'000'000ULL;
  s.quality = static_cast<uint8_t>(Quality::Good);
  s.sequence = seq;
  s.value_type = static_cast<uint8_t>(t);
  return s;
}

TEST(ILRM, ilp_double_line) {
  Sample s = mk(ValueType::Double, 5);
  s.value_double = 98.5;
  std::string line = ilp_line(s);
  EXPECT_TRUE(line.find("samples,quality=GOOD") == 0);
  EXPECT_TRUE(line.find("point_id=1i") != std::string::npos);
  EXPECT_TRUE(line.find("sequence=5i") != std::string::npos);
  EXPECT_TRUE(line.find("value_double=98.5") != std::string::npos);
  EXPECT_TRUE(line.find("source_ts=") != std::string::npos);
}

TEST(ILRM, ilp_bool_line) {
  Sample s = mk(ValueType::Bool, 6);
  s.value_bool = 1;
  std::string line = ilp_line(s);
  EXPECT_TRUE(line.find("value_bool=true") != std::string::npos);
  EXPECT_TRUE(line.find("value_double=") == std::string::npos);
}

TEST(ILRM, ilp_int_line) {
  Sample s = mk(ValueType::Int64, 7);
  s.value_int = -42;
  std::string line = ilp_line(s);
  EXPECT_TRUE(line.find("value_long=-42i") != std::string::npos);
}

TEST(ILRM, ilp_missing_source_time_omits_field) {
  Sample s = mk(ValueType::Double, 8);
  s.source_ts_ns = 0; // 缺失
  std::string line = ilp_line(s);
  EXPECT_TRUE(line.find("source_ts=") == std::string::npos);
}

TEST(ILRM, ilp_ends_with_ingress_ts) {
  Sample s = mk(ValueType::Double, 9);
  s.value_double = 1.0;
  std::string line = ilp_line(s);
  EXPECT_TRUE(line.rfind("1700000000000000000\n") != std::string::npos);
}
