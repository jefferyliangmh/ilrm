#pragma once
// Sparkplug B（ISO/IEC 20237）Payload 的手写 protobuf 编码器（无 protobuf 库依赖，可单测）。
// 仅实现监督级需要的字段：Payload(timestamp/metrics/seq) + Metric(name/alias/timestamp/datatype/value)。
// 字段号与线类型严格对齐 sparkplug_b.proto（proto2，package org.eclipse.tahu.protobuf）。
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ilrm::sparkplug {

// Sparkplug B DataType（与 sparkplug_b.proto 枚举一致）
enum class DataType : uint32_t {
  Int8 = 1, Int16 = 2, Int32 = 3, Int64 = 4,
  UInt8 = 5, UInt16 = 6, UInt32 = 7, UInt64 = 8,
  Float = 9, Double = 10, Boolean = 11, String = 12,
  DateTime = 13, Text = 14,
};

// ---- protobuf 编码原语 ----
inline void put_varint(std::string& o, uint64_t v) {
  while (v >= 0x80u) {
    o.push_back(static_cast<char>((v & 0x7fu) | 0x80u));
    v >>= 7u;
  }
  o.push_back(static_cast<char>(v));
}

inline void put_tag(std::string& o, uint32_t field, uint32_t wire_type) {
  put_varint(o, (static_cast<uint64_t>(field) << 3u) | wire_type);
}

inline void put_bytes(std::string& o, uint32_t field, const std::string& data) {
  put_tag(o, field, 2); // length-delimited
  put_varint(o, data.size());
  o += data;
}

inline void put_fixed64(std::string& o, uint32_t field, uint64_t v) {
  put_tag(o, field, 1); // 64-bit
  for (int i = 0; i < 8; i++) o.push_back(static_cast<char>((v >> (i * 8)) & 0xff));
}

// ---- Metric（Sparkplug Payload.Metric）----
struct Metric {
  std::string name;         // field 1
  uint64_t alias = 0;       // field 2（0=不写）
  uint64_t timestamp = 0;   // field 3
  DataType datatype = DataType::Double; // field 4
  enum class Kind : uint8_t { None, Double, Bool, Int64, String } kind = Kind::None;
  double double_value = 0;  // field 13（fixed64）
  bool boolean_value = false; // field 14（varint）
  int64_t int_value = 0;    // field 11（varint, long_value）
  std::string string_value; // field 16（length-delimited）

  static Metric make_double(const std::string& n, double v) {
    Metric m; m.name = n; m.datatype = DataType::Double; m.kind = Kind::Double; m.double_value = v; return m;
  }
  static Metric make_bool(const std::string& n, bool v) {
    Metric m; m.name = n; m.datatype = DataType::Boolean; m.kind = Kind::Bool; m.boolean_value = v; return m;
  }
  static Metric make_int64(const std::string& n, int64_t v) {
    Metric m; m.name = n; m.datatype = DataType::Int64; m.kind = Kind::Int64; m.int_value = v; return m;
  }
  static Metric make_string(const std::string& n, const std::string& v) {
    Metric m; m.name = n; m.datatype = DataType::String; m.kind = Kind::String; m.string_value = v; return m;
  }

  void encode(std::string& out) const {
    std::string m;
    if (!name.empty()) put_bytes(m, 1, name);
    if (alias != 0) { put_tag(m, 2, 0); put_varint(m, alias); }
    if (timestamp != 0) { put_tag(m, 3, 0); put_varint(m, timestamp); }
    if (static_cast<uint32_t>(datatype) != 0) { put_tag(m, 4, 0); put_varint(m, static_cast<uint32_t>(datatype)); }
    switch (kind) {
      case Kind::Double: { uint64_t bits; std::memcpy(&bits, &double_value, 8); put_fixed64(m, 13, bits); break; }
      case Kind::Bool: put_tag(m, 14, 0); put_varint(m, boolean_value ? 1 : 0); break;
      case Kind::Int64: put_tag(m, 11, 0); put_varint(m, static_cast<uint64_t>(int_value)); break;
      case Kind::String: put_bytes(m, 16, string_value); break;
      case Kind::None: break;
    }
    put_bytes(out, 2, m); // Payload.metrics 是 repeated，field 2
  }
};

// ---- Payload（Sparkplug Payload）----
struct Payload {
  uint64_t timestamp = 0;  // field 1
  uint64_t seq = 0;        // field 3
  std::vector<Metric> metrics;

  std::string encode() const {
    std::string out;
    if (timestamp != 0) { put_tag(out, 1, 0); put_varint(out, timestamp); }
    for (const auto& m : metrics) m.encode(out);
    if (seq != 0) { put_tag(out, 3, 0); put_varint(out, seq); }
    return out;
  }
};

// ---- protobuf 解码原语（订阅侧：把 EMQX 收到的 Sparkplug 载荷解析回度量）----
struct Reader {
  const uint8_t* p;
  const uint8_t* end;
  explicit Reader(const std::string& s)
      : p(reinterpret_cast<const uint8_t*>(s.data())), end(p + s.size()) {}

  [[nodiscard]] bool eof() const { return p >= end; }

  uint64_t read_varint() {
    uint64_t v = 0;
    int shift = 0;
    while (p < end && shift < 64) {
      const uint8_t b = *p++;
      v |= static_cast<uint64_t>(b & 0x7fu) << shift;
      if (!(b & 0x80u)) return v;
      shift += 7;
    }
    return v;
  }

  uint64_t read_fixed64() {
    uint64_t v = 0;
    for (int i = 0; i < 8 && p < end; i++) v |= static_cast<uint64_t>(*p++) << (i * 8);
    return v;
  }

  std::string read_bytes() {
    const uint64_t len = read_varint();
    const size_t n = (p + len > end) ? static_cast<size_t>(end - p) : static_cast<size_t>(len);
    std::string s(reinterpret_cast<const char*>(p), n);
    p += n;
    return s;
  }

  // 跳过未知/不关心的字段（wire type: 0=varint 1=64bit 2=len 5=32bit）
  void skip(uint32_t wire_type) {
    switch (wire_type) {
      case 0: read_varint(); break;
      case 1: if (p + 8 <= end) p += 8; break;
      case 2: read_bytes(); break;
      case 5: if (p + 4 <= end) p += 4; break;
      default: break;
    }
  }
};

inline bool decode_metric(const std::string& bytes, Metric& m) {
  Reader r(bytes);
  while (!r.eof()) {
    const uint64_t tag = r.read_varint();
    const uint32_t field = static_cast<uint32_t>(tag >> 3u);
    const uint32_t wt = static_cast<uint32_t>(tag & 7u);
    switch (field) {
      case 1: if (wt == 2) m.name = r.read_bytes(); else r.skip(wt); break;
      case 2: if (wt == 0) m.alias = r.read_varint(); else r.skip(wt); break;
      case 3: if (wt == 0) m.timestamp = r.read_varint(); else r.skip(wt); break;
      case 4: if (wt == 0) m.datatype = static_cast<DataType>(r.read_varint()); else r.skip(wt); break;
      case 11: if (wt == 0) { m.kind = Metric::Kind::Int64; m.int_value = static_cast<int64_t>(r.read_varint()); } else r.skip(wt); break;
      case 13: if (wt == 1) { const uint64_t bits = r.read_fixed64(); m.kind = Metric::Kind::Double; std::memcpy(&m.double_value, &bits, 8); } else r.skip(wt); break;
      case 14: if (wt == 0) { m.kind = Metric::Kind::Bool; m.boolean_value = r.read_varint() != 0; } else r.skip(wt); break;
      default: r.skip(wt); break;
    }
  }
  return true;
}

inline bool decode_payload(const std::string& bytes, Payload& p) {
  Reader r(bytes);
  while (!r.eof()) {
    const uint64_t tag = r.read_varint();
    const uint32_t field = static_cast<uint32_t>(tag >> 3u);
    const uint32_t wt = static_cast<uint32_t>(tag & 7u);
    switch (field) {
      case 1: if (wt == 0) p.timestamp = r.read_varint(); else r.skip(wt); break;
      case 2: if (wt == 2) { const std::string mb = r.read_bytes(); Metric m; decode_metric(mb, m); p.metrics.push_back(std::move(m)); } else r.skip(wt); break;
      case 3: if (wt == 0) p.seq = r.read_varint(); else r.skip(wt); break;
      default: r.skip(wt); break;
    }
  }
  return true;
}

} // namespace ilrm::sparkplug
