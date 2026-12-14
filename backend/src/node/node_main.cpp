// ilrm_node：B2 合并单进程数据面（采集 → 有界队列 → 报警 / 历史），节点内不回环公网 MQTT。
// 线程模型（多线程，非单线程）：
//   采集线程：模拟器/协议 → 归一化（死区+缺源时间）→ 更新快照 → push 到报警队列 + 历史队列
//   报警线程：报警队列 pop → 越限检测 → ISA-18.2 状态机 → 报警事件（PG）
//   历史线程：历史队列 pop → ILP 批量 → QuestDB
// 网关（REST/WS）在后续步骤并入（复用 gateway 逻辑）。
#include <libpq-fe.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ilrm/alarm/limit_detector.hpp"
#include "ilrm/alarm/state_machine.hpp"
#include "ilrm/hist/ilp_writer.hpp"
#include "ilrm/node/sample_queue.hpp"
#include "ilrm/normalize/deadband.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sim/simulator.hpp"

#include <drogon/drogon.h>
#include <drogon/WebSocketController.h>
#include <realtime.pb.h>

using namespace drogon;
using namespace ilrm;
using namespace ilrm::alarm;
using namespace ilrm::node;
using namespace ilrm::sim;

namespace {

std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

// 快照（报警/历史线程只写最新值，网关后续读）
std::mutex g_snap_mu;
std::unordered_map<uint64_t, Sample> g_snap;

// 采集线程：模拟器 → 归一化 → 报警队列 + 历史队列
void acq_thread(SampleQueue* alarm_q, SampleQueue* hist_q) {
  SimConfig sc;
  sc.interval_ns = 1'000'000'000ULL;  // 1 s
  sc.base_time_ns = now_ns();
  sc.points = make_demo_points(300);
  Simulator sim(sc);

  std::unordered_map<uint64_t, ilrm::normalize::Deadband> deadbands;
  std::unordered_set<uint64_t> published_once;
  for (const auto& pt : sc.points) {
    ilrm::normalize::DeadbandConfig dc;  // 演示无死区；生产按点表配置
    deadbands.emplace(pt.point_id, ilrm::normalize::Deadband(dc));
  }

  while (!g_stop) {
    for (const auto& s : sim.step()) {
      const bool first = (published_once.find(s.point_id) == published_once.end());
      const double v = (static_cast<ValueType>(s.value_type) == ValueType::Bool)
          ? (s.value_bool ? 1.0 : 0.0) : s.value_double;
      if (!deadbands[s.point_id].should_publish(v, s.ingress_ts_ns, first)) continue;  // FR-FLOW-01
      published_once.insert(s.point_id);
      {
        std::lock_guard<std::mutex> lk(g_snap_mu);
        g_snap[s.point_id] = s;
      }
      alarm_q->push(s);
      hist_q->push(s);
    }
    std::this_thread::sleep_for(std::chrono::nanoseconds(sc.interval_ns));
  }
}

// 报警规则（来自 PG alarm_rule 表，与后台配置 CRUD 统一）
struct AlarmRule {
  uint64_t point_id = 0;
  std::string kind;
  double setpoint = 0.0;
  double deadband = 0.0;
  double deviation_limit = 0.0;
  double rate_limit = 0.0;
  uint64_t on_delay_ns = 0;
  uint64_t off_delay_ns = 0;
};

PGconn* g_pg = nullptr;

// SR-01/17.10 安全默认值：口令从环境变量读
bool pg_connect() {
  const char* pass = std::getenv("ILRM_PG_PASSWORD");
  if (!pass) { std::fprintf(stderr, "[ilrm-node] 缺 ILRM_PG_PASSWORD 环境变量（报警规则不加载）\n"); return false; }
  const char* host = std::getenv("ILRM_PG_HOST"); if (!host) host = "47.100.177.44";
  const std::string conn = std::string("host=") + host + " port=5432 dbname=ilrm user=ilrm password=" + pass + " sslmode=require";
  g_pg = PQconnectdb(conn.c_str());
  return g_pg && PQstatus(g_pg) == CONNECTION_OK;
}

std::vector<AlarmRule> load_rules_from_pg() {
  std::vector<AlarmRule> rules;
  if (!g_pg) return rules;
  PGresult* res = PQexec(g_pg,
      "SELECT point_id, kind, setpoint, deadband, on_delay_ms, off_delay_ms, deviation_limit, rate_limit "
      "FROM alarm_rule WHERE status='active' ORDER BY id");
  if (!res || PQresultStatus(res) != PGRES_TUPLES_OK) { if (res) PQclear(res); return rules; }
  const int n = PQntuples(res);
  for (int i = 0; i < n; i++) {
    AlarmRule r;
    r.point_id = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 0)));
    r.kind = PQgetvalue(res, i, 1);
    r.setpoint = PQgetisnull(res, i, 2) ? 0.0 : std::atof(PQgetvalue(res, i, 2));
    r.deadband = PQgetisnull(res, i, 3) ? 0.0 : std::atof(PQgetvalue(res, i, 3));
    r.on_delay_ns = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 4))) * 1'000'000ULL;
    r.off_delay_ns = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 5))) * 1'000'000ULL;
    r.deviation_limit = PQgetisnull(res, i, 6) ? 0.0 : std::atof(PQgetvalue(res, i, 6));
    r.rate_limit = PQgetisnull(res, i, 7) ? 0.0 : std::atof(PQgetvalue(res, i, 7));
    rules.push_back(std::move(r));
  }
  PQclear(res);
  return rules;
}

// 报警线程：报警队列 pop → 越限检测（PG 规则）→ 状态机 → 事件打印
void alarm_thread(SampleQueue* q, const std::vector<AlarmRule>& rules) {
  std::unordered_map<uint64_t, LimitDetector> dets;
  std::unordered_map<uint64_t, Record> recs;
  for (const auto& r : rules) {
    LimitDetector::Config c;
    c.kind = (r.kind == "high") ? LimitKind::High :
             (r.kind == "highhigh") ? LimitKind::HighHigh :
             (r.kind == "low") ? LimitKind::Low :
             (r.kind == "lowlow") ? LimitKind::LowLow :
             (r.kind == "deviation") ? LimitKind::Deviation :
             (r.kind == "rate") ? LimitKind::Rate : LimitKind::High;
    c.setpoint = r.setpoint;
    c.deadband = r.deadband;
    c.deviation_limit = r.deviation_limit;
    c.rate_limit = r.rate_limit;
    c.on_delay_ns = r.on_delay_ns;
    c.off_delay_ns = r.off_delay_ns;
    dets[r.point_id] = LimitDetector(c);
    recs[r.point_id] = Record{};
  }
  std::fprintf(stderr, "[ilrm-node] 报警线程加载 %zu 条规则\n", rules.size());
  while (!g_stop) {
    Sample s;
    if (!q->try_pop(s)) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); continue; }
    auto dit = dets.find(s.point_id);
    if (dit == dets.end()) continue;
    const std::optional<Event> ev = dit->second.update(s.value_double, s.ingress_ts_ns);
    if (!ev) continue;
    Record& r = recs[s.point_id];
    const Record old = r;
    r = step(r, *ev, dit->second.active());
    if (r.state != old.state) {
      std::fprintf(stderr, "[ilrm-node] 报警 点 %llu -> %s\n",
          static_cast<unsigned long long>(s.point_id), to_string(r.state));
    }
  }
}

// 历史线程：历史队列 pop → ILP 批量 → QuestDB
void hist_thread(SampleQueue* q) {
  ilrm::hist::IlpWriter::Config c;
  c.host = "47.100.177.44";
  c.port = 9009;
  ilrm::hist::IlpWriter writer(c);
  writer.connect();
  while (!g_stop) {
    Sample s;
    if (!q->try_pop(s)) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); continue; }
    if (writer.is_open()) writer.write(s);
  }
  writer.flush();
}

} // namespace

// ---- 网关控制器（B2：读内存快照 g_snap，非 MQTT；跨机到云端才序列化）----
class NodeApi : public drogon::HttpController<NodeApi> {
public:
  METHOD_LIST_BEGIN
  ADD_METHOD_TO(NodeApi::health, "/api/health", Get);
  ADD_METHOD_TO(NodeApi::points, "/api/points", Get);
  METHOD_LIST_END

  void health(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody("{\"status\":\"ok\"}");
    cb(r);
  }

  void points(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    std::vector<Sample> samples;
    {
      std::lock_guard<std::mutex> lk(g_snap_mu);
      for (const auto& kv : g_snap) samples.push_back(kv.second);
    }
    std::sort(samples.begin(), samples.end(),
              [](const Sample& a, const Sample& b) { return a.point_id < b.point_id; });
    std::string body = "{\"count\":" + std::to_string(samples.size()) + ",\"points\":[";
    bool first = true;
    for (const auto& s : samples) {
      if (!first) body += ",";
      first = false;
      const bool digital = (static_cast<ValueType>(s.value_type) == ValueType::Bool);
      body += "{\"id\":" + std::to_string(s.point_id) +
              ",\"name\":\"" + point_name(s.point_id) + "\"" +
              ",\"unit\":\"" + point_unit(s.point_id) + "\"" +
              ",\"type\":\"" + std::string(digital ? "digital" : "analog") + "\"}";
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }
};

// ---- Protobuf 二进制帧（FR-RT-02：Sample → ilrm::rt::Sample）----
ilrm::rt::Sample to_pb_sample(const Sample& s) {
  ilrm::rt::Sample pb;
  pb.set_point_id(s.point_id);
  pb.set_ingress_ts_ns(s.ingress_ts_ns);
  if (s.source_ts_ns) pb.set_source_ts_ns(s.source_ts_ns);
  switch (static_cast<Quality>(s.quality)) {
    case Quality::Good:      pb.set_quality(ilrm::rt::Q_GOOD);      break;
    case Quality::Uncertain: pb.set_quality(ilrm::rt::Q_UNCERTAIN); break;
    default:                 pb.set_quality(ilrm::rt::Q_BAD);       break;
  }
  pb.set_status_code(s.status_code);
  pb.set_sequence(s.sequence);
  switch (static_cast<ValueType>(s.value_type)) {
    case ValueType::Bool:   pb.set_bool_value(s.value_bool != 0); break;
    case ValueType::Int64:  pb.set_int_value(s.value_int);       break;
    case ValueType::Double: pb.set_double_value(s.value_double); break;
    case ValueType::Enum:   pb.set_enum_value(s.value_enum);     break;
  }
  return pb;
}

// WS 客户端集合 + 广播（快照帧，FR-RT-02）
std::mutex g_ws_mu;
std::unordered_set<WebSocketConnectionPtr> g_ws_clients;

void bcast_snapshot() {
  std::vector<Sample> samples;
  {
    std::lock_guard<std::mutex> lk(g_snap_mu);
    for (const auto& kv : g_snap) samples.push_back(kv.second);
  }
  ilrm::rt::Frame frame;
  frame.set_kind(ilrm::rt::Frame::SNAPSHOT);
  frame.set_ts_ns(now_ns());
  ilrm::rt::Snapshot snap;
  for (const auto& s : samples) *snap.add_samples() = to_pb_sample(s);
  snap.set_snap_version(1);  // FR-RT-01 快照版本
  frame.set_payload(snap.SerializeAsString());
  const std::string bin = frame.SerializeAsString();
  std::vector<WebSocketConnectionPtr> targets;
  {
    std::lock_guard<std::mutex> lk(g_ws_mu);
    targets.assign(g_ws_clients.begin(), g_ws_clients.end());
  }
  for (const auto& ws : targets) {
    if (ws && ws->connected()) ws->send(bin.data(), bin.size(), WebSocketMessageType::Binary);
  }
}

void bcast_thread_fn() {
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    bcast_snapshot();
  }
}

// WS 控制器（/ws：周期广播快照帧，含质量/双时间戳/序列号）
class NodeWs : public drogon::WebSocketController<NodeWs> {
public:
  WS_PATH_LIST_BEGIN
  WS_PATH_ADD("/ws");
  WS_PATH_LIST_END

  void handleNewConnection(const HttpRequestPtr&, const WebSocketConnectionPtr& ws) override {
    std::lock_guard<std::mutex> lk(g_ws_mu);
    g_ws_clients.insert(ws);
  }
  void handleConnectionClosed(const WebSocketConnectionPtr& ws) override {
    std::lock_guard<std::mutex> lk(g_ws_mu);
    g_ws_clients.erase(ws);
  }
  void handleNewMessage(const WebSocketConnectionPtr&, std::string&&, const WebSocketMessageType&) override {}
};

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  SampleQueue::Config qc;
  SampleQueue alarm_q(qc);
  SampleQueue hist_q(qc);

  // 报警规则从 PG alarm_rule 加载（FR-CFG 报警域）
  pg_connect();
  const std::vector<AlarmRule> rules = load_rules_from_pg();
  std::fprintf(stderr, "[ilrm-node] 加载 %zu 条报警规则\n", rules.size());

  std::thread acq(acq_thread, &alarm_q, &hist_q);
  std::thread alarm(alarm_thread, &alarm_q, std::cref(rules));
  std::thread hist(hist_thread, &hist_q);
  std::thread bcast(bcast_thread_fn);

  std::fprintf(stderr, "[ilrm-node] B2 单进程数据面已启动（采集→队列→报警/历史→网关，多线程）\n");

  // 网关（Drogon 主线程）：节点内 REST 读内存快照，不回环公网 MQTT
  drogon::app().addListener("127.0.0.1", 8080).run();

  acq.join();
  alarm.join();
  hist.join();
  return 0;
}
