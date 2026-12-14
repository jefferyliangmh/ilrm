// Sparkplug protobuf 手写编码器测试（阶段 2 厂级总线）。
#include <cstring>
#include <string>
#include "ilrm/sparkplug/sparkplug.hpp"
#include <gtest/gtest.h>

using namespace ilrm::sparkplug;

TEST(ILRM, varint_encoding) {
  std::string o;
  put_varint(o, 0);
  EXPECT_EQ(o.size(), static_cast<size_t>(1));
  EXPECT_EQ(static_cast<uint8_t>(o[0]), 0u);

  o.clear();
  put_varint(o, 300);
  EXPECT_EQ(o.size(), static_cast<size_t>(2));
  EXPECT_EQ(static_cast<uint8_t>(o[0]), 0xAC); // 10101100
  EXPECT_EQ(static_cast<uint8_t>(o[1]), 0x02);
}

TEST(ILRM, double_metric_encodes_ieee754) {
  Metric m = Metric::make_double("temp", 1.5);
  std::string out;
  m.encode(out);

  // 1.5 的 IEEE754 double = 0x3FF8000000000000，小端字节 00 00 00 00 00 00 F8 3F
  const uint64_t expected = 0x3FF8000000000000ULL;
  const std::string le(8, '\0');
  const char* p = reinterpret_cast<const char*>(&expected);
  (void)le;
  // 在编码结果里查找这 8 个字节（小端）
  const std::string want(p, p + 8);
  EXPECT_TRUE(out.find(want) != std::string::npos);
}

TEST(ILRM, metric_name_and_datatype) {
  Metric m = Metric::make_double("pressure", 50.0);
  std::string out;
  m.encode(out);
  EXPECT_TRUE(out.find("pressure") != std::string::npos);
  // datatype=Double(10) 的 tag: field 4 wire 0 → 0x20，后跟 varint 10 = 0x0A
  const std::string tag_datatype("\x20\x0A", 2);
  EXPECT_TRUE(out.find(tag_datatype) != std::string::npos);
}

TEST(ILRM, payload_seq_and_timestamp) {
  Payload p;
  p.seq = 5;
  p.timestamp = 1000;
  p.metrics.push_back(Metric::make_bool("pump", true));
  const std::string out = p.encode();
  // seq=5: field 3 wire 0 → 0x18, varint 5 = 0x05
  const std::string seq_bytes("\x18\x05", 2);
  EXPECT_TRUE(out.find(seq_bytes) != std::string::npos);
  // bool true: field 14 wire 0 → (14<<3)|0 = 112 = 0x70, varint 1 = 0x01
  const std::string bool_bytes("\x70\x01", 2);
  EXPECT_TRUE(out.find(bool_bytes) != std::string::npos);
}

TEST(ILRM, payload_roundtrip_structure) {
  Payload p;
  p.seq = 42;
  p.metrics.push_back(Metric::make_double("temp", 98.5));
  p.metrics.push_back(Metric::make_bool("pump", false));
  const std::string out = p.encode();
  EXPECT_TRUE(!out.empty());
  EXPECT_TRUE(out.find("temp") != std::string::npos);
  EXPECT_TRUE(out.find("pump") != std::string::npos);
}

TEST(ILRM, encode_decode_roundtrip) {
  Payload p;
  p.seq = 7;
  p.timestamp = 123456789;
  p.metrics.push_back(Metric::make_double("temperature", 98.5));
  p.metrics.push_back(Metric::make_bool("pump_running", true));
  p.metrics.push_back(Metric::make_int64("counter", -42));

  const std::string bytes = p.encode();
  Payload d;
  EXPECT_TRUE(decode_payload(bytes, d));
  EXPECT_EQ(d.seq, static_cast<uint64_t>(7));
  EXPECT_EQ(d.timestamp, static_cast<uint64_t>(123456789));
  EXPECT_EQ(d.metrics.size(), static_cast<size_t>(3));

  EXPECT_EQ(d.metrics[0].name, std::string("temperature"));
  EXPECT_EQ(d.metrics[0].kind, Metric::Kind::Double);
  EXPECT_NEAR(d.metrics[0].double_value, 98.5, 1e-9);

  EXPECT_EQ(d.metrics[1].name, std::string("pump_running"));
  EXPECT_EQ(d.metrics[1].kind, Metric::Kind::Bool);
  EXPECT_EQ(d.metrics[1].boolean_value, true);

  EXPECT_EQ(d.metrics[2].name, std::string("counter"));
  EXPECT_EQ(d.metrics[2].kind, Metric::Kind::Int64);
  EXPECT_EQ(d.metrics[2].int_value, static_cast<int64_t>(-42));
}
