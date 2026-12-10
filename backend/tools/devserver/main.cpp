// 自包含开发/联调服务器（阶段 1 垂直薄片演示，标准库 + Winsock，无 Drogon 依赖）。
// 职责：① 托管前端 dist 静态文件；② REST /api/health、/api/points、/api/alarms；
//       ③ WebSocket /ws 实时推送（快照 + 增量，JSON 文本帧）。
// 实时数据用已验证的核心纯逻辑（simulator → limit_detector → state_machine）生成，
// 演示「模拟器 → 报警 → 画面」端到端，不依赖 QuestDB/EMQX。
// 生产网关为 Drogon（src/gateway/gateway_main.cpp），本文件仅用于本地联调。
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "ilrm/alarm/limit_detector.hpp"
#include "ilrm/alarm/state_machine.hpp"
#include "ilrm/common/quality.hpp"
#include "ilrm/common/sample.hpp"
#include "ilrm/common/timestamp.hpp"
#include "ilrm/sim/simulator.hpp"

using namespace ilrm;
using namespace ilrm::alarm;
using namespace ilrm::sim;

namespace {

// ---------------- 全局状态 ----------------
std::atomic<bool> g_stop{false};
std::mutex g_clients_mu;
std::vector<SOCKET> g_clients;                    // WebSocket 连接（广播）
std::mutex g_snap_mu;
std::unordered_map<uint64_t, Sample> g_snapshot;  // 最新值快照（point_id -> sample）
std::mutex g_alarm_mu;
Record g_alarm;                                    // 温度 High 报警记录
bool g_alarm_active = false;

// 历史缓冲（追加式，供 /api/history 查询；演示用，生产路径查 QuestDB）
std::mutex g_hist_mu;
std::vector<Sample> g_history;
constexpr size_t kHistoryCap = 200000;             // 约 18 小时（1Hz × 3 点）

std::string g_static_dir;

// ---------------- SHA-1（WebSocket 握手）----------------
struct Sha1 {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  uint64_t len = 0;
  uint8_t buf[64] = {0};
  size_t buflen = 0;

  void update(const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    len += n;
    while (n > 0) {
      const size_t take = (64 - buflen) < n ? (64 - buflen) : n;
      std::memcpy(buf + buflen, p, take);
      buflen += take; p += take; n -= take;
      if (buflen == 64) { process(); buflen = 0; }
    }
  }
  static uint32_t rol(uint32_t v, int b) { return (v << b) | (v >> (32 - b)); }
  void process() {
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
      w[i] = (static_cast<uint32_t>(buf[i*4]) << 24) | (buf[i*4+1] << 16) | (buf[i*4+2] << 8) | buf[i*4+3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      uint32_t f, k;
      if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
      else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
      uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }
  std::string digest() {
    const uint64_t bits = len * 8;
    update("\x80", 1);
    while (buflen != 56) update("\x00", 1);
    uint8_t lb[8];
    for (int i = 0; i < 8; i++) lb[i] = static_cast<uint8_t>(bits >> (56 - i * 8));
    update(lb, 8);
    std::string out(20, '\0');
    for (int i = 0; i < 5; i++) {
      out[i*4]   = static_cast<char>((h[i] >> 24) & 0xff);
      out[i*4+1] = static_cast<char>((h[i] >> 16) & 0xff);
      out[i*4+2] = static_cast<char>((h[i] >> 8) & 0xff);
      out[i*4+3] = static_cast<char>(h[i] & 0xff);
    }
    return out;
  }
};

std::string base64_encode(const std::string& in) {
  static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  for (size_t i = 0; i < in.size(); i += 3) {
    const uint32_t n = static_cast<uint8_t>(in[i]) << 16 |
                       (i + 1 < in.size() ? static_cast<uint8_t>(in[i+1]) << 8 : 0) |
                       (i + 2 < in.size() ? static_cast<uint8_t>(in[i+2]) : 0);
    out += T[(n >> 18) & 63]; out += T[(n >> 12) & 63];
    out += (i + 1 < in.size()) ? T[(n >> 6) & 63] : '=';
    out += (i + 2 < in.size()) ? T[n & 63] : '=';
  }
  return out;
}

// ---------------- 网络工具 ----------------
std::string recv_until(SOCKET s, const std::string& delim) {
  std::string buf;
  char c;
  while (buf.size() < 65536 && recv(s, &c, 1, 0) > 0) {
    buf += c;
    if (buf.size() >= delim.size() && buf.compare(buf.size() - delim.size(), delim.size(), delim) == 0) break;
  }
  return buf;
}

std::string read_http_request(SOCKET s) { return recv_until(s, "\r\n\r\n"); }

// ASCII 大小写不敏感（RFC 7230：头字段名大小写不敏感）
std::string ascii_lower(std::string s) {
  for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

bool send_all(SOCKET s, const std::string& data) {
  size_t off = 0;
  while (off < data.size()) {
    const int n = send(s, data.data() + off, static_cast<int>(data.size() - off), 0);
    if (n <= 0) return false;
    off += static_cast<size_t>(n);
  }
  return true;
}

// ---------------- 内容类型与静态文件 ----------------
std::string content_type(const std::string& path) {
  auto ext = path.substr(path.find_last_of('.') == std::string::npos ? 0 : path.find_last_of('.') + 1);
  if (ext == "html") return "text/html; charset=utf-8";
  if (ext == "js") return "application/javascript; charset=utf-8";
  if (ext == "css") return "text/css; charset=utf-8";
  if (ext == "svg") return "image/svg+xml";
  if (ext == "json") return "application/json; charset=utf-8";
  if (ext == "png") return "image/png";
  if (ext == "ico") return "image/x-icon";
  if (ext == "woff2") return "font/woff2";
  return "application/octet-stream";
}

std::string read_file(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return "";
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

// ---------------- JSON 序列化（Sample）----------------
std::string sample_json(const Sample& s) {
  char buf[256];
  const char* q = quality_name(static_cast<Quality>(s.quality));
  std::snprintf(buf, sizeof buf,
    "{\"pointId\":%llu,\"ingressTsNs\":%llu,\"sourceTsNs\":%llu,\"quality\":\"%s\","
    "\"statusCode\":%u,\"sequence\":%llu,\"value\":",
    static_cast<unsigned long long>(s.point_id),
    static_cast<unsigned long long>(s.ingress_ts_ns),
    static_cast<unsigned long long>(s.source_ts_ns),
    q, s.status_code,
    static_cast<unsigned long long>(s.sequence));
  std::string out = buf;
  switch (static_cast<ValueType>(s.value_type)) {
    case ValueType::Bool: out += (s.value_bool ? "true" : "false"); break;
    case ValueType::Int64: out += std::to_string(s.value_int); break;
    case ValueType::Double: { char d[40]; std::snprintf(d, sizeof d, "%.6f", s.value_double); out += d; break; }
    case ValueType::Enum: out += std::to_string(s.value_enum); break;
  }
  out += "}";
  return out;
}

// ---------------- WebSocket 帧 ----------------
// 读一帧（客户端→服务器已掩码）
std::string ws_read_frame(SOCKET s) {
  uint8_t hdr[2];
  if (recv(s, reinterpret_cast<char*>(hdr), 2, 0) != 2) return "";
  const bool fin = (hdr[0] & 0x80) != 0;
  const uint8_t opcode = hdr[0] & 0x0f;
  const bool masked = (hdr[1] & 0x80) != 0;
  uint64_t len = hdr[1] & 0x7f;
  if (len == 126) { uint8_t e[2]; recv(s, reinterpret_cast<char*>(e), 2, 0); len = (e[0] << 8) | e[1]; }
  else if (len == 127) { uint8_t e[8]; recv(s, reinterpret_cast<char*>(e), 8, 0); len = 0; for (int i = 0; i < 8; i++) len = (len << 8) | e[i]; }
  uint8_t mask[4] = {0};
  if (masked) recv(s, reinterpret_cast<char*>(mask), 4, 0);
  std::string payload(len, '\0');
  if (len > 0) {
    size_t off = 0;
    while (off < len) {
      const int n = recv(s, payload.data() + off, static_cast<int>(len - off), 0);
      if (n <= 0) return "";
      off += static_cast<size_t>(n);
    }
    if (masked) for (size_t i = 0; i < payload.size(); i++) payload[i] ^= mask[i % 4];
  }
  (void)fin;
  if (opcode == 0x8) return ""; // 关闭帧
  return payload;
}

// 写一帧（服务器→客户端不掩码，文本帧）
bool ws_send_text(SOCKET s, const std::string& text) {
  std::string frame;
  if (text.size() < 126) {
    frame += static_cast<char>(0x81);
    frame += static_cast<char>(text.size());
  } else if (text.size() < 65536) {
    frame += static_cast<char>(0x81);
    frame += static_cast<char>(126);
    frame += static_cast<char>((text.size() >> 8) & 0xff);
    frame += static_cast<char>(text.size() & 0xff);
  } else {
    frame += static_cast<char>(0x81);
    frame += static_cast<char>(127);
    const uint64_t n = text.size();
    for (int i = 7; i >= 0; i--) frame += static_cast<char>((n >> (i * 8)) & 0xff);
  }
  frame += text;
  return send_all(s, frame);
}

// ---------------- 数据线程：模拟器 → 快照 + 报警 + 历史 ----------------
void data_thread() {
  SimConfig sc;
  sc.interval_ns = 1'000'000'000ULL; // 1 s
  constexpr int kPreSeedSteps = 300; // 预填充最近 5 分钟
  // 基准时间 = 墙钟时间 - 预填充时长，使历史落在过去、实时数据落在当下
  sc.base_time_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count()) -
      static_cast<uint64_t>(kPreSeedSteps) * sc.interval_ns;
  sc.points = {
      {1, ValueType::Double, 90.0, 30.0, 6.0, 0.5},  // 温度（模拟量，周期 6s，跨过 100）
      {2, ValueType::Double, 50.0, 10.0, 10.0, 0.3}, // 压力（模拟量）
      {3, ValueType::Bool,   0.0, 1.0, 20.0, 0.0},   // 进料泵运行（数字量，0/1 方波）
  };
  Simulator sim(sc);
  LimitDetector temp_det({LimitKind::High, 100.0, 2.0, ms_to_ns(200), 0});

  // 预填充最近 5 分钟历史，便于立即查询（不广播）
  for (int i = 0; i < kPreSeedSteps; i++) {
    for (const auto& s : sim.step()) {
      std::lock_guard<std::mutex> lk(g_hist_mu);
      g_history.push_back(s);
    }
  }

  std::fprintf(stderr, "[data] 数据线程启动，1 Hz 生成温度/压力(模拟量) + 泵状态(数字量)\n");
  while (!g_stop) {
    for (const auto& s : sim.step()) {
      {
        std::lock_guard<std::mutex> lk(g_snap_mu);
        g_snapshot[s.point_id] = s;
      }
      // 历史缓冲（限长）
      {
        std::lock_guard<std::mutex> lk(g_hist_mu);
        g_history.push_back(s);
        if (g_history.size() > kHistoryCap) g_history.erase(g_history.begin(), g_history.begin() + (g_history.size() - kHistoryCap));
      }
      // 温度越限检测 + 状态机
      if (s.point_id == 1) {
        if (auto ev = temp_det.update(s.value_double, s.ingress_ts_ns)) {
          std::lock_guard<std::mutex> lk(g_alarm_mu);
          g_alarm = step(g_alarm, *ev, temp_det.active());
          g_alarm_active = temp_det.active();
        }
      }
      // 广播增量
      const std::string msg = "{\"kind\":\"DELTA\",\"samples\":[" + sample_json(s) + "]}";
      std::lock_guard<std::mutex> lk(g_clients_mu);
      for (auto it = g_clients.begin(); it != g_clients.end();) {
        if (!ws_send_text(*it, msg)) it = g_clients.erase(it);
        else ++it;
      }
    }
    std::this_thread::sleep_for(std::chrono::nanoseconds(sc.interval_ns));
  }
}

// ---------------- 连接处理 ----------------
void handle_http(SOCKET s) {
  const std::string req = read_http_request(s);
  if (req.empty()) { closesocket(s); return; }
  // 请求行
  const size_t sp1 = req.find(' ');
  const size_t sp2 = req.find(' ', sp1 + 1);
  const std::string path = (sp1 != std::string::npos && sp2 != std::string::npos)
      ? req.substr(sp1 + 1, sp2 - sp1 - 1) : "/";

  // WebSocket 升级（头名大小写不敏感）
  const std::string req_lower = ascii_lower(req);
  if (path == "/ws" && req_lower.find("upgrade: websocket") != std::string::npos) {
    const std::string magic = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    size_t kp = req_lower.find("sec-websocket-key:");
    std::string key;
    if (kp != std::string::npos) {
      key = req.substr(kp + 18); // 值从原始 req 取（base64 大小写敏感）
      key = key.substr(0, key.find("\r\n"));
      while (!key.empty() && (key.front() == ' ')) key.erase(0, 1);
      while (!key.empty() && (key.back() == ' ' || key.back() == '\r')) key.pop_back();
    }
    Sha1 sha; sha.update(key.data(), key.size()); sha.update(magic.data(), magic.size());
    const std::string accept = base64_encode(sha.digest());
    std::string resp =
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
    if (!send_all(s, resp)) { closesocket(s); return; }

    // 注册客户端
    {
      std::lock_guard<std::mutex> lk(g_clients_mu);
      g_clients.push_back(s);
    }
    // 先发快照
    {
      std::lock_guard<std::mutex> lk(g_snap_mu);
      std::string msg = "{\"kind\":\"SNAPSHOT\",\"samples\":[";
      bool first = true;
      for (const auto& kv : g_snapshot) {
        if (!first) msg += ",";
        msg += sample_json(kv.second);
        first = false;
      }
      msg += "]}";
      ws_send_text(s, msg);
    }
    // 读循环（客户端订阅消息，忽略内容）
    while (!g_stop) {
      const std::string p = ws_read_frame(s);
      if (p.empty()) break;
    }
    // 注销
    {
      std::lock_guard<std::mutex> lk(g_clients_mu);
      for (auto it = g_clients.begin(); it != g_clients.end(); ++it) {
        if (*it == s) { g_clients.erase(it); break; }
      }
    }
    closesocket(s);
    return;
  }

  // API
  if (path.rfind("/api/", 0) == 0) {
    std::string body;
    std::string ctype = "application/json; charset=utf-8";
    if (path == "/api/health") {
      body = "{\"status\":\"ok\"}";
    } else if (path == "/api/points") {
      std::lock_guard<std::mutex> lk(g_snap_mu);
      body = "{\"points\":" + std::to_string(g_snapshot.size()) + "}";
    } else if (path == "/api/alarms") {
      std::lock_guard<std::mutex> lk(g_alarm_mu);
      body = "{\"alarms\":[{\"id\":\"A1\",\"pointId\":1,\"name\":\"反应器温度高\","
             "\"priority\":2,\"state\":\"" + std::string(to_string(g_alarm.state)) + "\","
             "\"active\":" + (g_alarm_active ? "true" : "false") + ","
             "\"ackRequired\":" + (is_ack_required(g_alarm.state) ? "true" : "false") + "}]}";
    } else if (path.rfind("/api/history", 0) == 0) {
      // 历史查询：points=1,2,3&from=<ns>&to=<ns>
      auto get_param = [&](const std::string& key) -> std::string {
        size_t pos = path.find(key + "=");
        if (pos == std::string::npos) return "";
        pos += key.size() + 1;
        size_t end = path.find('&', pos);
        return path.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
      };
      std::vector<uint64_t> points;
      {
        const std::string plist = get_param("points");
        size_t start = 0;
        while (start < plist.size()) {
          const size_t comma = plist.find(',', start);
          const std::string tok = plist.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
          if (!tok.empty()) points.push_back(std::stoull(tok));
          if (comma == std::string::npos) break;
          start = comma + 1;
        }
      }
      uint64_t from = 0, to = UINT64_MAX;
      try { from = std::stoull(get_param("from")); } catch (...) {}
      try { to = std::stoull(get_param("to")); } catch (...) {}

      // 按入口时间戳分组（同一时刻所有点对齐）
      std::map<uint64_t, std::unordered_map<uint64_t, Sample>> by_ts;
      {
        std::lock_guard<std::mutex> lk(g_hist_mu);
        for (const auto& sm : g_history) {
          if (sm.ingress_ts_ns >= from && sm.ingress_ts_ns <= to) {
            by_ts[sm.ingress_ts_ns][sm.point_id] = sm;
          }
        }
      }
      std::string rows;
      bool first_row = true;
      for (const auto& kv : by_ts) {
        std::string vals;
        bool first_val = true;
        for (uint64_t pid : points) {
          if (!first_val) vals += ",";
          first_val = false;
          auto it = kv.second.find(pid);
          if (it == kv.second.end()) { vals += "null"; continue; }
          const Sample& sm = it->second;
          switch (static_cast<ValueType>(sm.value_type)) {
            case ValueType::Bool: vals += (sm.value_bool ? "1" : "0"); break;
            case ValueType::Int64: vals += std::to_string(sm.value_int); break;
            case ValueType::Double: { char d[40]; std::snprintf(d, sizeof d, "%.6f", sm.value_double); vals += d; break; }
            case ValueType::Enum: vals += std::to_string(sm.value_enum); break;
          }
        }
        if (!first_row) rows += ",";
        first_row = false;
        rows += "{\"t\":" + std::to_string(kv.first / 1'000'000ULL) + ",\"v\":[" + vals + "]}";
      }
      body = "{\"points\":[";
      for (size_t i = 0; i < points.size(); i++) { if (i) body += ","; body += std::to_string(points[i]); }
      body += "],\"rows\":[" + rows + "]}";
    } else {
      body = "{\"error\":\"not found\"}";
    }
    std::string resp = "HTTP/1.1 200 OK\r\nContent-Type: " + ctype +
                       "\r\nContent-Length: " + std::to_string(body.size()) +
                       "\r\nConnection: close\r\n\r\n" + body;
    send_all(s, resp);
    closesocket(s);
    return;
  }

  // 静态文件
  std::string file_path = (path == "/") ? "/index.html" : path;
  if (file_path.find("..") != std::string::npos) { closesocket(s); return; }
  const std::string body = read_file(g_static_dir + file_path);
  if (body.empty()) {
    const std::string notfound = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send_all(s, notfound);
    closesocket(s);
    return;
  }
  std::string resp = "HTTP/1.1 200 OK\r\nContent-Type: " + content_type(file_path) +
                     "\r\nContent-Length: " + std::to_string(body.size()) +
                     "\r\nConnection: close\r\n\r\n" + body;
  send_all(s, resp);
  closesocket(s);
}

} // namespace

int main(int argc, char** argv) {
  const uint16_t port = (argc > 1) ? static_cast<uint16_t>(std::atoi(argv[1])) : 8080;
  g_static_dir = (argc > 2) ? argv[2] : "frontend/dist";
  // 确保静态目录以 / 结尾
  if (!g_static_dir.empty() && g_static_dir.back() != '/' && g_static_dir.back() != '\\')
    g_static_dir += "/";

  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);

  SOCKET listen_sock = socket(AF_INET, SOCK_STREAM, 0);
  int reuse = 1;
  setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = INADDR_ANY;
  addr.sin_port = htons(port);
  bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  listen(listen_sock, 16);

  std::fprintf(stderr, "[server] 监听 http://127.0.0.1:%u ，静态目录 %s（Ctrl-C 停止）\n",
               port, g_static_dir.c_str());

  std::thread data(data_thread);
  data.detach();

  while (!g_stop) {
    sockaddr_in peer{};
    int plen = sizeof(peer);
    SOCKET c = accept(listen_sock, reinterpret_cast<sockaddr*>(&peer), &plen);
    if (c == INVALID_SOCKET) continue;
    std::thread t([c] {
      try { handle_http(c); }
      catch (...) { closesocket(c); }  // 线程体根部捕获，杜绝异常逃逸（错误实践清单 #4）
    });
    t.detach();
  }

  closesocket(listen_sock);
  WSACleanup();
  return 0;
}
