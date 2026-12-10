#pragma once
// QuestDB InfluxDB Line Protocol（ILP）行格式化 —— 纯函数、无外部依赖、可单测。
// 对应概要设计 §11.1 的 samples 表：quality 为 SYMBOL（写入标签集），其余为字段集，
// 指定时间戳 = ingress_ts_ns（纳秒）。
#include <cstdio>
#include <string>

#include "ilrm/common/sample.hpp"

namespace ilrm::hist {

inline std::string ilp_line(const Sample& s, const std::string& measurement = "samples") {
  std::string out;
  out.reserve(176);
  out += measurement;

  // 标签集（SYMBOL 列）：质量（低基数）
  out += ",quality=";
  switch (static_cast<Quality>(s.quality)) {
    case Quality::Good: out += "GOOD"; break;
    case Quality::Uncertain: out += "UNCERTAIN"; break;
    case Quality::Bad: out += "BAD"; break;
  }
  out += ' ';

  auto append_int = [&out](const char* key, uint64_t v) {
    out += key;
    out += '=';
    out += std::to_string(v);
    out += 'i';
  };

  // 字段集
  append_int("point_id", s.point_id);
  out += ',';
  append_int("sequence", s.sequence);
  out += ',';
  append_int("status_code", s.status_code);
  out += ',';

  switch (static_cast<ValueType>(s.value_type)) {
    case ValueType::Bool:
      out += "value_bool=";
      out += (s.value_bool ? "true" : "false");
      break;
    case ValueType::Int64:
      out += "value_long=";
      out += std::to_string(s.value_int);
      out += 'i';
      break;
    case ValueType::Double: {
      char buf[40];
      std::snprintf(buf, sizeof buf, "%.17g", s.value_double);
      out += "value_double=";
      out += buf;
      break;
    }
    case ValueType::Enum:
      out += "value_enum=";
      out += std::to_string(s.value_enum);
      out += 'i';
      break;
  }

  // 源时间（可空）：缺失时不写该字段
  if (s.source_ts_ns != 0) {
    out += ',';
    append_int("source_ts", s.source_ts_ns);
  }

  // 指定时间戳（纳秒）
  out += ' ';
  out += std::to_string(s.ingress_ts_ns);
  out += '\n';
  return out;
}

} // namespace ilrm::hist
