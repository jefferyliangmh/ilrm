// 实时网关（rt-gateway）生产实现：订阅 EMQX Sparkplug 实时 → 快照/增量 → WebSocket；
// 历史查询走 QuestDB（/history）；REST 最小集（/health /points /alarms）。
// 数据流：uns-edge(Sparkplug→EMQX) → gateway(EMQX→WebSocket→浏览器)，hist-writer(EMQX→QuestDB)。
#include <drogon/drogon.h>
#include <drogon/HttpClient.h>
#include <drogon/HttpController.h>
#include <drogon/WebSocketController.h>
#include <MQTTClient.h>
#include <json/json.h>
#include <libpq-fe.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <realtime.pb.h>
#include <opentelemetry/exporters/otlp/otlp_http_metric_exporter.h>
#include <opentelemetry/exporters/otlp/otlp_http_metric_exporter_options.h>
#include <opentelemetry/metrics/provider.h>
#include <opentelemetry/sdk/metrics/meter_provider.h>
#include <opentelemetry/sdk/metrics/export/periodic_exporting_metric_reader.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ilrm/common/sample.hpp"
#include "ilrm/audit/audit.hpp"
#include "ilrm/security/cert_expiry.hpp"
#include "ilrm/time/clock.hpp"
#include "ilrm/security/jwt_verify.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

using namespace drogon;
using namespace ilrm;
using namespace ilrm::sparkplug;

namespace {

// ---- 最新值快照（线程安全）----
class SnapshotStore {
public:
  void put(const Sample& s) {
    std::unique_lock lk(mu_);
    map_[s.point_id] = s;
  }
  [[nodiscard]] std::vector<Sample> all() const {
    std::shared_lock lk(mu_);
    std::vector<Sample> v;
    v.reserve(map_.size());
    for (const auto& kv : map_) v.push_back(kv.second);
    return v;
  }
  // 取单点最新样本（供报表执行/统计）
  [[nodiscard]] std::optional<Sample> get(uint64_t pid) const {
    std::shared_lock lk(mu_);
    auto it = map_.find(pid);
    if (it == map_.end()) return std::nullopt;
    return it->second;
  }
  [[nodiscard]] size_t size() const {
    std::shared_lock lk(mu_);
    return map_.size();
  }
private:
  mutable std::shared_mutex mu_;
  std::unordered_map<uint64_t, Sample> map_;
};

SnapshotStore g_snapshot;

uint64_t now_ns(); // 前置声明（audit 在 now_ns 定义前使用）

// ---- 审计日志（FR-SEC-01 不可否认）----
ilrm::audit::AuditLog g_audit;

// ---- PostgreSQL（meta 模块落库）----
PGconn* g_pg = nullptr;

bool pg_connect() {
  // SR-01/17.10 安全默认值：口令/地址从环境变量读，不写死源码
  const char* host = std::getenv("ILRM_PG_HOST"); if (!host) host = "47.100.177.44";
  const char* port = std::getenv("ILRM_PG_PORT"); if (!port) port = "5432";
  const char* user = std::getenv("ILRM_PG_USER"); if (!user) user = "ilrm";
  const char* pass = std::getenv("ILRM_PG_PASSWORD");
  if (!pass) { std::fprintf(stderr, "[gw] 缺 ILRM_PG_PASSWORD 环境变量（安全默认值禁止写死口令）\n"); return false; }
  // sslmode=require（SR-01：PostgreSQL 加密）；connect_timeout/statement_timeout 防网络抖动阻塞 Drogon 线程
  const std::string conn = std::string("host=") + host + " port=" + port + " dbname=ilrm user=" + user +
      " password=" + pass + " sslmode=require connect_timeout=10 options='-c statement_timeout=5000'";
  g_pg = PQconnectdb(conn.c_str());
  if (!g_pg || PQstatus(g_pg) != CONNECTION_OK) return false;
  std::fprintf(stderr, "[gw] PostgreSQL SSL: %s\n", PQsslInUse(g_pg) ? "已加密" : "未加密");
  return true;
}

void pg_audit(const ilrm::audit::AuditEvent& e) {
  if (!g_pg) return;
  char sql[256];
  std::snprintf(sql, sizeof sql,
      "INSERT INTO audit_event(seq, ts_ns, actor_id, action_id, resource_id, result_code) VALUES (%llu, %llu, %u, %u, %u, %u)",
      static_cast<unsigned long long>(e.seq),
      static_cast<unsigned long long>(e.ts_ns),
      e.actor_id, e.action, e.resource, e.result);
  PGresult* res = PQexec(g_pg, sql);
  if (res) PQclear(res);
}

// 报警事件日志查询 helper（id → point_id/kind/occurred_at_ns/priority/area），供 ack/shelve 用
bool alarm_lookup(uint64_t id, uint64_t& pid, std::string& kind, uint64_t& occ_ns, int& prio, std::string& area) {
  if (!g_pg) return false;
  char sql[128];
  std::snprintf(sql, sizeof sql,
      "SELECT point_id, kind, occurred_at_ns, priority, area FROM alarm_event WHERE id = %llu",
      static_cast<unsigned long long>(id));
  PGresult* res = PQexec(g_pg, sql);
  bool ok = false;
  if (res && PQntuples(res) > 0) {
    pid = std::stoull(PQgetvalue(res, 0, 0));
    kind = PQgetvalue(res, 0, 1);
    occ_ns = std::stoull(PQgetvalue(res, 0, 2));
    prio = std::atoi(PQgetvalue(res, 0, 3));
    area = PQgetisnull(res, 0, 4) ? "" : PQgetvalue(res, 0, 4);
    ok = true;
  }
  if (res) PQclear(res);
  return ok;
}

// 报警状态迁移：INSERT 一条事件日志（append-only，FR-ALARM-07 幂等键 = point_id+kind+occurred_at_ns）
// shelve_until_ns：搁置到期时间（0=不搁置）；suppress_reason：FR-ALARM-05 设备/运行抑制原因（可见）
// 用 PQexecParams 参数化（SR-05/17.4：禁止字符串拼 SQL）
void alarm_insert_state(uint64_t pid, const std::string& kind, uint64_t occ_ns, int prio, const char* state,
                        const std::string& area, uint64_t shelve_until_ns = 0, const std::string& suppress_reason = "") {
  if (!g_pg) return;
  char spid[32], sprio[8], socc[32];
  std::snprintf(spid, sizeof spid, "%llu", static_cast<unsigned long long>(pid));
  std::snprintf(sprio, sizeof sprio, "%d", prio);
  std::snprintf(socc, sizeof socc, "%llu", static_cast<unsigned long long>(occ_ns));
  const char* sarea = area.empty() ? nullptr : area.c_str();
  const char* sreason = suppress_reason.empty() ? nullptr : suppress_reason.c_str();
  std::string shelve_buf;
  const char* sshelve = nullptr;
  if (shelve_until_ns) { shelve_buf = std::to_string(shelve_until_ns); sshelve = shelve_buf.c_str(); }
  const char* paramValues[8] = { spid, kind.c_str(), sprio, socc, state, sarea, sshelve, sreason };
  const int paramLengths[8] = {0,0,0,0,0,0,0,0};
  const int paramFormats[8] = {0,0,0,0,0,0,0,0};
  PGresult* res = PQexecParams(g_pg,
      "INSERT INTO alarm_event(point_id, kind, priority, occurred_at_ns, state, area, shelve_until_ns, suppress_reason) "
      "VALUES ($1,$2,$3,$4,$5,$6,$7,$8)",
      8, nullptr, paramValues, paramLengths, paramFormats, 0);
  if (res) PQclear(res);
}

// 查询某点当前活跃报警数（供 /api/stats 的 alarmCount；DISTINCT ON 取每 (point_id,kind) 最新态再数活跃）
long pg_alarm_count(uint64_t pid) {
  if (!g_pg) return 0;
  char sql[256];  // SQL 较长（含 DISTINCT ON 子查询 + 状态列表），缓冲区需足够避免截断
  std::snprintf(sql, sizeof sql,
      "SELECT count(*) FROM (SELECT DISTINCT ON (point_id, kind) state FROM alarm_event "
      "WHERE point_id = %llu ORDER BY point_id, kind, id DESC) t "
      "WHERE state IN ('UNACK','ACKED','SHELVED','RTNUN')",
      static_cast<unsigned long long>(pid));
  PGresult* res = PQexec(g_pg, sql);
  long n = 0;
  if (res && PQntuples(res) > 0) n = std::atol(PQgetvalue(res, 0, 0));
  if (res) PQclear(res);
  return n;
}

// ---- JWT 验证器（OIDC 资源服务器，FR-SEC-02/03）----
ilrm::security::JwtVerifier g_jwt;
bool g_jwt_ready = false;

// ---- 画面配置（只读，rt-gateway「画面配置只读 API」）----
std::string g_alarm_config = "{}";
std::string g_config_version = "unknown";  // 当前生效发布包版本（读 release/current.json，FR-ENG-05）
bool g_maintenance = false;                 // 维护模式（FR-OPS-08，持久化 release/maintenance.json）

static void audit(uint16_t action, uint32_t resource, uint8_t result) {
  ilrm::audit::AuditEvent e;
  e.ts_ns = now_ns();
  e.actor_id = 0; // 匿名（OIDC 接入后填真实用户 ID）
  e.action = action;
  e.resource = resource;
  e.result = result;
  e.seq = g_audit.record(e); // 取分配的单调序号
  pg_audit(e); // meta 落库（PostgreSQL）
}

// 校验 Authorization: Bearer <token>，成功返回 claims（FR-SEC-02）
bool verify_auth(const HttpRequestPtr& req, Json::Value& claims) {
  const std::string auth = req->getHeader("Authorization");
  const std::string prefix = "Bearer ";
  if (auth.compare(0, prefix.size(), prefix) != 0) return false;
  const std::string token = auth.substr(prefix.size());
  if (!g_jwt_ready || !g_jwt.verify(token, claims)) return false;
  if (claims.isMember("exp") &&
      ilrm::security::jwt_expired(claims["exp"].asUInt64(), now_ns() / 1'000'000'000ULL))
    return false;
  return true;
}

// 读取 PEM 证书的 notAfter（纳秒）；失败返回 0
uint64_t cert_not_after_ns(const std::string& path) {
  BIO* bio = BIO_new_file(path.c_str(), "rb");
  if (!bio) return 0;
  X509* cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
  BIO_free(bio);
  if (!cert) return 0;
  const ASN1_TIME* na = X509_get0_notAfter(cert);
  struct tm tm;
  uint64_t ns = 0;
  if (ASN1_TIME_to_tm(na, &tm)) {
    ns = static_cast<uint64_t>(_mkgmtime(&tm)) * 1'000'000'000ULL;
  }
  X509_free(cert);
  return ns;
}

// 同步 TCP 端口探测（运维台服务状态；超时 300ms）
bool port_open(const char* host, int port) {
#ifdef _WIN32
  SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == INVALID_SOCKET) return false;
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_port = htons(static_cast<u_short>(port));
  inet_pton(AF_INET, host, &sa.sin_addr);
  u_long nb = 1;
  ioctlsocket(s, FIONBIO, &nb);
  const int rc = connect(s, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
  bool up = false;
  if (rc == 0) {
    up = true;
  } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
    fd_set w;
    FD_ZERO(&w); FD_SET(s, &w);
    timeval tv{0, 300000};
    if (select(0, nullptr, &w, nullptr, &tv) > 0) up = true;
  }
  closesocket(s);
  return up;
#else
  return false;
#endif
}

// 磁盘剩余（GB）（FR-OPS-10 容量预测输入：D 盘安装盘可用空间）
double disk_free_gb() {
#ifdef _WIN32
  ULARGE_INTEGER free{}, total{}, totalFree{};
  if (GetDiskFreeSpaceExA("D:\\", &free, &total, &totalFree)) {
    return static_cast<double>(free.QuadPart) / (1024.0 * 1024 * 1024);
  }
#endif
  return -1;
}

// OpenTelemetry OTLP 指标导出（FR-OBS-02）：初始化 MeterProvider + OTLP HTTP exporter。
// collector 不可达时直接跳过（否则周期导出的 HTTP 连接会阻塞主链路导致卡死）。
void init_otlp() {
  if (!port_open("127.0.0.1", 4318)) {
    std::fprintf(stderr, "[gw] OTLP collector 不可达（127.0.0.1:4318），跳过 OTLP 导出\n");
    return;
  }
  try {
    namespace otlp = opentelemetry::exporter::otlp;
    namespace sdkmetrics = opentelemetry::sdk::metrics;
    otlp::OtlpHttpMetricExporterOptions opts;
    opts.url = "http://127.0.0.1:4318/v1/metrics";  // OTLP HTTP collector 地址（部署期配置）
    auto exporter = std::unique_ptr<sdkmetrics::PushMetricExporter>(
        new otlp::OtlpHttpMetricExporter(opts));
    sdkmetrics::PeriodicExportingMetricReaderOptions ropts;
    ropts.export_interval_millis = std::chrono::milliseconds(60000);
    ropts.export_timeout_millis = std::chrono::milliseconds(30000);
    auto reader = std::unique_ptr<sdkmetrics::MetricReader>(
        new sdkmetrics::PeriodicExportingMetricReader(std::move(exporter), ropts));
    auto provider = opentelemetry::nostd::shared_ptr<sdkmetrics::MeterProvider>(new sdkmetrics::MeterProvider());
    provider->AddMetricReader(std::move(reader));

    // 注册指标（FR-OBS-01 指标集）：实时点数（ObservableGauge，周期导出时回调读当前值）
    auto meter = provider->GetMeter("ilrm.gateway", "1.0.0");
    auto points_gauge = meter->CreateInt64ObservableGauge("ilrm.points", "实时点数", "1");
    // ObservableCallbackPtr = void(*)(ObserverResult, void*)；ObserverResult 是 variant<int64,double> 的共享指针
    points_gauge->AddCallback([](opentelemetry::metrics::ObserverResult result, void*) {
      using IntObs = opentelemetry::nostd::shared_ptr<opentelemetry::metrics::ObserverResultT<int64_t>>;
      auto obs = opentelemetry::nostd::get<IntObs>(result);
      if (obs) obs->Observe(static_cast<int64_t>(g_snapshot.all().size()));
    }, nullptr);
    std::fprintf(stderr, "[gw] OTLP 指标导出已初始化（points 点数）\n");
  } catch (...) {
    std::fprintf(stderr, "[gw] OTLP 初始化失败（collector 不可达，静默，不影响主链路）\n");
  }
}

// 同步式 QuestDB /exec 查询（回调返回解析后的 JSON root）
void questdb_query(const std::string& sql, std::function<void(bool, const Json::Value&)> cb) {
  auto client = HttpClient::newHttpClient("http://47.100.177.44:9000");
  auto qreq = HttpRequest::newHttpRequest();
  qreq->setMethod(Get);
  qreq->setPath("/exec");
  qreq->setParameter("query", sql);
  client->sendRequest(qreq, [cb](ReqResult result, const HttpResponsePtr& resp) {
    Json::Value root;
    if (result != ReqResult::Ok || !resp) { cb(false, root); return; }
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream ss(std::string(resp->getBody()));
    if (!Json::parseFromStream(rb, ss, &root, &errs)) { cb(false, root); return; }
    cb(true, root);
  });
}

// ---- WebSocket 客户端集合（广播）----
std::mutex g_ws_mu;
std::unordered_set<WebSocketConnectionPtr> g_ws_clients;

// 在线会话（FR-OPS-09）：WS 客户端 peer 地址 + 连接时间
struct SessionInfo {
  std::string peer;
  uint64_t connected_at_ns;
};
std::mutex g_session_mu;
std::unordered_map<WebSocketConnectionPtr, SessionInfo> g_sessions;

// 广播发送队列（生产者：MQTT 回调；消费者：独立发送线程）。有界队列，满则丢弃旧帧（实时值允许丢帧）。
struct BcastItem {
  std::string data;
  WebSocketConnectionPtr ws;
};
std::mutex g_bcast_mu;
std::deque<BcastItem> g_bcast_q;
std::condition_variable g_bcast_cv;
std::atomic<bool> g_bcast_stop{false};
// FR-OBS-01 指标：MQTT 消息到达计数（到达率）+ 广播丢弃计数 + 广播队列深度（g_bcast_q.size）
std::atomic<uint64_t> g_msg_count{0};
std::atomic<uint64_t> g_msg_count_prev{0};
std::atomic<uint64_t> g_drop_count{0};
// FR-TIME-05 时钟步跳监测（/api/ops 周期观察，检测 >1s 的时钟跳变）
ilrm::time::ClockMonitor g_clock;

void bcast_thread_fn() {
  while (!g_bcast_stop.load()) {
    BcastItem item;
    {
      std::unique_lock<std::mutex> lk(g_bcast_mu);
      g_bcast_cv.wait(lk, [] { return g_bcast_stop.load() || !g_bcast_q.empty(); });
      if (g_bcast_q.empty()) { if (g_bcast_stop.load()) break; continue; }
      item = std::move(g_bcast_q.front());
      g_bcast_q.pop_front();
    }
    try {
      if (item.ws && item.ws->connected()) {
        item.ws->send(item.data.data(), item.data.size(), WebSocketMessageType::Binary);
      }
    } catch (...) { /* 发送异常忽略，不阻塞 */ }
  }
}

void bcast_push(const std::string& bin) {
  std::vector<WebSocketConnectionPtr> targets;
  {
    std::lock_guard<std::mutex> lk(g_ws_mu);
    targets.assign(g_ws_clients.begin(), g_ws_clients.end());
  }
  {
    std::lock_guard<std::mutex> lk(g_bcast_mu);
    for (const auto& ws : targets) {
      if (!ws) continue;
      if (g_bcast_q.size() >= 1000) { g_drop_count.fetch_add(1, std::memory_order_relaxed); break; }  // 有界：积压超 1000 丢弃（丢帧保活）
      g_bcast_q.push_back(BcastItem{bin, ws});
    }
  }
  g_bcast_cv.notify_all();
}

// ---- JSON 序列化（与前端 types.ts 对齐：camelCase）----
// ---- Protobuf 二进制帧（FR-RT-02）：Sample → ilrm::rt::Sample，快照/增量 → Frame 序列化 ----
// 用途：替代 JSON 文本帧，10k 点规模下解码开销更小；浏览器侧用 protobufjs 解码。
ilrm::rt::Sample to_pb_sample(const Sample& s) {
  ilrm::rt::Sample pb;
  pb.set_point_id(s.point_id);
  pb.set_ingress_ts_ns(s.ingress_ts_ns);
  if (s.source_ts_ns) pb.set_source_ts_ns(s.source_ts_ns);
  // 质量映射（显式，避免枚举序号耦合）：ilrm::Quality → ilrm::rt::Quality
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

// 构建二进制帧：Frame.kind + payload = Snapshot / Delta 序列化
ilrm::rt::Frame make_frame(ilrm::rt::Frame_Kind kind, const std::vector<Sample>& samples) {
  ilrm::rt::Frame frame;
  frame.set_kind(kind);
  frame.set_ts_ns(now_ns());
  if (kind == ilrm::rt::Frame::SNAPSHOT) {
    ilrm::rt::Snapshot snap;
    for (const auto& s : samples) *snap.add_samples() = to_pb_sample(s);
    snap.set_snap_version(1);  // FR-RT-01 快照版本，配合增量对齐
    frame.set_payload(snap.SerializeAsString());
  } else {
    ilrm::rt::Delta delta;
    for (const auto& s : samples) *delta.add_samples() = to_pb_sample(s);
    frame.set_payload(delta.SerializeAsString());
  }
  return frame;
}

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

// 度量名 → 点 ID（p<id> 解析；生产由 NBIRTH alias 绑定）
uint64_t point_id_of(const std::string& name) {
  return ilrm::sim::point_id_of(name);
}

// ---- MQTT 订阅线程（EMQX Sparkplug → 快照 + 广播）----
std::atomic<bool> g_stop{false};

void mqtt_thread_fn() {
  MQTTClient client;
  int rc = MQTTClient_create(&client, "ssl://47.100.177.44:8883", "ilrm-gateway",
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[gw] MQTT create 失败 rc=%d\n", rc); return; }
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer;
  conn.cleansession = 1;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 0;
  ssl.trustStore = nullptr;
  ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
  conn.ssl = &ssl;
  rc = MQTTClient_connect(client, &conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[gw] MQTT connect 失败 rc=%d\n", rc); return; }
  const std::string topic = "spBv1.0/ilrm/NDATA/+"; // 通配：所有边缘节点（uns-edge / acq-opcua 等）
  rc = MQTTClient_subscribe(client, topic.c_str(), 0);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[gw] MQTT subscribe 失败 rc=%d\n", rc); return; }
  std::fprintf(stderr, "[gw] 订阅 %s\n", topic.c_str());

  uint64_t seq = 0;
  while (!g_stop) {
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* msg = nullptr;
    rc = MQTTClient_receive(client, &t, &tlen, &msg, 5000);
    if (rc != MQTTCLIENT_SUCCESS || !msg) continue;
    g_msg_count.fetch_add(1, std::memory_order_relaxed);  // FR-OBS-01 到达率计数

    Payload p;
    if (decode_payload(std::string(static_cast<const char*>(msg->payload), msg->payloadlen), p)) {
      const uint64_t ingress = now_ns();
      // 先收集质量 metric（name+"/quality" → point_id → quality 0/1/2，FR-QUAL-01 质量穿过边界）
      std::unordered_map<uint64_t, uint8_t> qmap;
      for (const auto& m : p.metrics) {
        const std::string& nm = m.name;
        if (nm.size() > 8 && nm.compare(nm.size() - 8, 8, "/quality") == 0) {
          const uint64_t qpid = point_id_of(nm.substr(0, nm.size() - 8));
          if (qpid) qmap[qpid] = static_cast<uint8_t>(m.int_value);
        }
      }
      std::vector<Sample> batch;   // 本批样本（构建 Delta 帧）
      for (const auto& m : p.metrics) {
        const std::string& nm = m.name;
        if (nm.size() > 8 && nm.compare(nm.size() - 8, 8, "/quality") == 0) continue;  // 跳过质量 metric
        const uint64_t pid = point_id_of(nm);
        if (pid == 0) continue;
        Sample s;
        s.point_id = pid;
        s.ingress_ts_ns = ingress;
        // 源时间用 metric timestamp（uns-edge 已写源时间），缺省回退 Payload 时间；FR-TIME-01
        s.source_ts_ns = (m.timestamp ? m.timestamp : p.timestamp) * 1'000'000ULL;
        const auto qit = qmap.find(pid);
        s.quality = (qit != qmap.end()) ? qit->second : static_cast<uint8_t>(Quality::Good);
        s.time_valid = 1;
        s.sequence = (m.alias ? m.alias : ++seq);   // 序列号用 metric alias（补传去重键）
        switch (m.kind) {
          case Metric::Kind::Double: s.value_type = static_cast<uint8_t>(ValueType::Double); s.value_double = m.double_value; break;
          case Metric::Kind::Bool: s.value_type = static_cast<uint8_t>(ValueType::Bool); s.value_bool = m.boolean_value ? 1 : 0; break;
          case Metric::Kind::Int64: s.value_type = static_cast<uint8_t>(ValueType::Int64); s.value_int = m.int_value; break;
          default: continue;
        }
        g_snapshot.put(s);
        batch.push_back(std::move(s));
      }
      // 广播增量（FR-RT-02 二进制 Protobuf 帧：Frame{DELTA, payload=Delta 序列化}）
      const std::string bin = make_frame(ilrm::rt::Frame::DELTA, batch).SerializeAsString();
      bcast_push(bin);   // 入广播队列，独立发送线程消费，避免阻塞 MQTT/event loop
    }
    MQTTClient_freeMessage(&msg);
    MQTTClient_free(t);
  }
  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
}

// ---- REST 控制器 ----
class ApiController : public HttpController<ApiController> {
public:
  METHOD_LIST_BEGIN
  ADD_METHOD_TO(ApiController::health, "/api/health", Get);
  ADD_METHOD_TO(ApiController::points, "/api/points", Get);
  ADD_METHOD_TO(ApiController::alarms, "/api/alarms", Get);
  ADD_METHOD_TO(ApiController::alarm_ack, "/api/alarms/{id}/ack", Post);
  ADD_METHOD_TO(ApiController::alarm_shelve, "/api/alarms/{id}/shelve", Post);
  ADD_METHOD_TO(ApiController::alarm_suppress, "/api/alarms/{id}/suppress", Post);
  ADD_METHOD_TO(ApiController::history, "/api/history", Get);
  ADD_METHOD_TO(ApiController::history_export, "/api/history/export", Get);
  ADD_METHOD_TO(ApiController::audit_list, "/api/audit", Get);
  ADD_METHOD_TO(ApiController::auth_check, "/api/auth", Get);
  ADD_METHOD_TO(ApiController::stats, "/api/stats", Get);
  ADD_METHOD_TO(ApiController::config, "/api/config", Get);
  ADD_METHOD_TO(ApiController::search, "/api/search", Get);
  ADD_METHOD_TO(ApiController::config_version, "/api/config/version", Get);
  ADD_METHOD_TO(ApiController::ops_maintenance, "/api/ops/maintenance", Get);
  ADD_METHOD_TO(ApiController::ops_maintenance, "/api/ops/maintenance", Post);
  ADD_METHOD_TO(ApiController::ops_logs, "/api/ops/logs", Get);
  ADD_METHOD_TO(ApiController::gfx_list, "/api/gfx", Get);
  ADD_METHOD_TO(ApiController::gfx_save, "/api/gfx", Post);
  ADD_METHOD_TO(ApiController::gfx_publish, "/api/gfx/{id}/publish", Post);
  ADD_METHOD_TO(ApiController::gfx_retire, "/api/gfx/{id}/retire", Post);
  ADD_METHOD_TO(ApiController::gfx_copy, "/api/gfx/{id}/copy", Post);
  ADD_METHOD_TO(ApiController::gfx_published, "/api/gfx/published", Get);
  ADD_METHOD_TO(ApiController::gfx_validate, "/api/gfx/{id}/validate", Get);
  ADD_METHOD_TO(ApiController::gfx_diff, "/api/gfx/{id}/diff", Get);
  ADD_METHOD_TO(ApiController::meta_points, "/api/meta/points", Get);
  ADD_METHOD_TO(ApiController::assets, "/api/assets", Get);
  ADD_METHOD_TO(ApiController::assets_tree, "/api/assets/tree", Get);
  ADD_METHOD_TO(ApiController::asset_rename, "/api/assets/{id}/rename", Post);
  ADD_METHOD_TO(ApiController::meta_point_save, "/api/meta/points", Post);
  ADD_METHOD_TO(ApiController::meta_point_retire, "/api/meta/points/{id}/retire", Post);
  ADD_METHOD_TO(ApiController::meta_points_export, "/api/meta/points/export", Get);
  ADD_METHOD_TO(ApiController::meta_points_import, "/api/meta/points/import", Post);
  ADD_METHOD_TO(ApiController::reports, "/api/reports", Get);
  ADD_METHOD_TO(ApiController::report_save, "/api/reports", Post);
  ADD_METHOD_TO(ApiController::report_run, "/api/reports/{id}/run", Post);
  ADD_METHOD_TO(ApiController::alarm_rules, "/api/alarms/rules", Get);
  ADD_METHOD_TO(ApiController::alarm_rule_save, "/api/alarms/rules", Post);
  ADD_METHOD_TO(ApiController::alarm_rule_retire, "/api/alarms/rules/{id}/retire", Post);
  ADD_METHOD_TO(ApiController::dict_list, "/api/dict", Get);
  ADD_METHOD_TO(ApiController::dict_save, "/api/dict", Post);
  ADD_METHOD_TO(ApiController::dict_retire, "/api/dict/{id}/retire", Post);
  ADD_METHOD_TO(ApiController::cert, "/api/cert", Get);
  ADD_METHOD_TO(ApiController::ops, "/api/ops", Get);
  // SPA fallback：精确匹配前端路由（无扩展名），静态资源（/assets、.proto 等）不受影响
  ADD_METHOD_VIA_REGEX(ApiController::spa_fallback, "^(?:/realtime|/trend|/gfx|/workspace|/alarms|/gfx-editor|/config|/audit|/health|/ops|/reports)?$", Get);
  METHOD_LIST_END

  void health(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_TEXT_PLAIN);
    r->setBody("ok");
    cb(r);
  }

  void points(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    audit(static_cast<uint16_t>(ilrm::audit::Action::Query), 0,
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    // 返回点元数据（id/name/unit/type），供前端展示单位（按 id 排序）
    auto samples = g_snapshot.all();
    std::sort(samples.begin(), samples.end(),
              [](const Sample& a, const Sample& b) { return a.point_id < b.point_id; });
    std::string body = "{\"count\":" + std::to_string(samples.size()) + ",\"points\":[";
    bool first = true;
    for (const auto& s : samples) {
      if (!first) body += ",";
      first = false;
      const bool digital = (static_cast<ValueType>(s.value_type) == ValueType::Bool);
      body += "{\"id\":" + std::to_string(s.point_id) +
              ",\"name\":\"" + ilrm::sim::point_name(s.point_id) + "\"" +
              ",\"unit\":\"" + ilrm::sim::point_unit(s.point_id) + "\"" +
              ",\"type\":\"" + std::string(digital ? "digital" : "analog") + "\"}";
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  void alarms(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    // 返回当前活跃报警（FR-ALARM-06 报警列表数据源）：
    // DISTINCT ON (point_id, kind) 取最新一条；过滤活跃态；到期搁置自动解除（视为恢复，FR-ALARM-04）。
    // 洪水过滤：?priority=N（只返回优先级 ≤N 的高优）+ ?area=xxx（责任区过滤）。
    const int maxPriority = req->getParameter("priority").empty() ? 99 : std::atoi(req->getParameter("priority").c_str());
    const std::string area = req->getParameter("area");
    const uint64_t now = now_ns();
    std::string body = "{\"alarms\":[";
    if (g_pg) {
      // 列序：0=id,1=point_id,2=kind,3=priority,4=state,5=occurred_at_ns,6=area,7=first_out,8=shelve_until_ns,9=suppress_reason
      const char* sql =
          "SELECT DISTINCT ON (point_id, kind) id, point_id, kind, priority, state, occurred_at_ns, area, first_out, shelve_until_ns, suppress_reason "
          "FROM alarm_event ORDER BY point_id, kind, id DESC";
      PGresult* res = PQexec(g_pg, sql);
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          const char* state = PQgetvalue(res, i, 4);
          const std::string st(state);
          if (st != "UNACK" && st != "ACKED" && st != "SHELVED" && st != "RTNUN") continue;
          // FR-ALARM-04 到期搁置自动解除：SHELVED 且 shelve_until_ns 已过 → 调用 step() 在到期时刻转移（INSERT UNACK 事件），而非查询端改状态
          if (st == "SHELVED" && !PQgetisnull(res, i, 8) &&
              static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 8))) < now) {
            const uint64_t spid = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 1)));
            const std::string skind = PQgetvalue(res, i, 2);
            const uint64_t socc = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 5)));
            const int sprio = std::atoi(PQgetvalue(res, i, 3));
            const std::string sarea = PQgetisnull(res, i, 6) ? "" : PQgetvalue(res, i, 6);
            alarm_insert_state(spid, skind, socc, sprio, "UNACK", sarea);  // 到期解除：状态机转移到 UNACK
            continue;
          }
          // FR-ALARM-06 洪水过滤：只返回优先级 ≤ maxPriority（数字越小越优先）
          if (std::atoi(PQgetvalue(res, i, 3)) > maxPriority) continue;
          // 责任区过滤（SR-03 RBAC）
          if (!area.empty() && area != (PQgetisnull(res, i, 6) ? "" : PQgetvalue(res, i, 6))) continue;
          if (!first) body += ",";
          first = false;
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"pointId\":" + std::string(PQgetvalue(res, i, 1)) +
                  ",\"kind\":\"" + std::string(PQgetvalue(res, i, 2)) + "\"" +
                  ",\"priority\":" + std::string(PQgetvalue(res, i, 3)) +
                  ",\"state\":\"" + state + "\"" +
                  ",\"occurredAtNs\":" + std::string(PQgetvalue(res, i, 5)) +
                  ",\"area\":\"" + (PQgetisnull(res, i, 6) ? "" : PQgetvalue(res, i, 6)) + "\"" +
                  ",\"firstOut\":" + std::string(PQgetisnull(res, i, 7) ? "false" : (std::strcmp(PQgetvalue(res, i, 7), "t") == 0 ? "true" : "false")) +
                  ",\"suppressReason\":\"" + (PQgetisnull(res, i, 9) ? "" : PQgetvalue(res, i, 9)) + "\"}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 报警确认（POST /alarms/{id}/ack）：状态迁移 ACKED + 审计（FR-ALARM、SR-05）
  void alarm_ack(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    Json::Value claims;
    if (!verify_auth(req, claims)) { respond(k401Unauthorized, "{\"error\":\"unauthorized\"}"); return; }
    uint64_t pid = 0, occ_ns = 0; std::string kind, area; int prio = 0;
    if (!alarm_lookup(id, pid, kind, occ_ns, prio, area)) { respond(k404NotFound, "{\"error\":\"not found\"}"); return; }
    alarm_insert_state(pid, kind, occ_ns, prio, "ACKED", area);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(pid),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 报警搁置（POST /alarms/{id}/shelve）：状态迁移 SHELVED + 到期时间（FR-ALARM-04）+ 审计
  void alarm_shelve(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    Json::Value claims;
    if (!verify_auth(req, claims)) { respond(k401Unauthorized, "{\"error\":\"unauthorized\"}"); return; }
    uint64_t pid = 0, occ_ns = 0; std::string kind, area; int prio = 0;
    if (!alarm_lookup(id, pid, kind, occ_ns, prio, area)) { respond(k404NotFound, "{\"error\":\"not found\"}"); return; }
    // 搁置到期时间（秒）：body.shelveSeconds，默认 3600s；FR-ALARM-04 到期自动解除
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    const uint64_t secs = (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("shelveSeconds"))
        ? root["shelveSeconds"].asUInt64() : 3600;
    const uint64_t until_ns = now_ns() + secs * 1'000'000'000ULL;
    alarm_insert_state(pid, kind, occ_ns, prio, "SHELVED", area, until_ns);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(pid),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 报警抑制（POST /alarms/{id}/suppress）：状态迁移 RUNSUPP + 抑制原因可见（FR-ALARM-05）
  void alarm_suppress(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    Json::Value claims;
    if (!verify_auth(req, claims)) { respond(k401Unauthorized, "{\"error\":\"unauthorized\"}"); return; }
    uint64_t pid = 0, occ_ns = 0; std::string kind, area; int prio = 0;
    if (!alarm_lookup(id, pid, kind, occ_ns, prio, area)) { respond(k404NotFound, "{\"error\":\"not found\"}"); return; }
    // 抑制原因（body.reason），默认「设备停止」；FR-ALARM-05 抑制原因可见
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    const std::string reason = (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("reason"))
        ? root["reason"].asString() : "设备停止";
    alarm_insert_state(pid, kind, occ_ns, prio, "RUNSUPP", area, 0, reason);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(pid),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 审计日志查询（FR-SEC-01）：返回最近 100 条
  void audit_list(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    // RBAC：需有效 JWT（FR-SEC-03 演示；生产按角色细分）
    Json::Value claims;
    if (!verify_auth(req, claims)) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(k401Unauthorized);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody("{\"error\":\"unauthorized\"}");
      cb(r);
      return;
    }
    const auto events = g_audit.recent(100);
    std::string body = "{\"audit\":[";
    bool first = true;
    for (const auto& e : events) {
      if (!first) body += ",";
      first = false;
      body += "{\"ts_ns\":" + std::to_string(e.ts_ns) +
              ",\"seq\":" + std::to_string(e.seq) +
              ",\"actor_id\":" + std::to_string(e.actor_id) +
              ",\"action\":" + std::to_string(e.action) +
              ",\"resource\":" + std::to_string(e.resource) +
              ",\"result\":" + std::to_string(e.result) + "}";
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // OIDC 认证检查（FR-SEC-02）：校验 Bearer token，返回 sub + 角色
  void auth_check(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    Json::Value claims;
    if (!verify_auth(req, claims)) { respond(k401Unauthorized, "{\"error\":\"unauthorized\"}"); return; }
    const std::string sub = claims.isMember("preferred_username")
        ? claims["preferred_username"].asString()
        : (claims.isMember("sub") ? claims["sub"].asString() : "");
    std::string body = "{\"sub\":\"" + sub + "\",\"roles\":[";
    const auto roles = ilrm::security::JwtVerifier::roles_of(claims);
    for (size_t i = 0; i < roles.size(); i++) { if (i) body += ","; body += "\"" + roles[i] + "\""; }
    body += "]}";
    respond(k200OK, body);
  }

  // 点统计（最大/最小+时刻；报警次数占位 0，待报警落库后补齐）
  void stats(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    const std::string point = req->getParameter("point");
    const std::string from = req->getParameter("from");
    const std::string to = req->getParameter("to");
    uint64_t from_us = 0, to_us = 0;
    try {
      if (!from.empty()) from_us = std::stoull(from) / 1000ULL; // ns → µs
      if (!to.empty()) to_us = std::stoull(to) / 1000ULL;
    } catch (...) { respond(k400BadRequest, "{}"); return; }

    const std::string base = "SELECT value_double, source_ts FROM samples WHERE point_id = " + point +
        " AND ts >= " + std::to_string(from_us) + " AND ts <= " + std::to_string(to_us) +
        " AND value_double IS NOT NULL ORDER BY value_double ";

    questdb_query(base + "DESC LIMIT 1", [respond, base, point](bool ok, const Json::Value& root) {
      double max_v = 0; uint64_t max_ts = 0; bool has = false;
      if (ok && root.isMember("dataset") && root["dataset"].isArray() && !root["dataset"].empty()) {
        const Json::Value& row = root["dataset"][0];
        max_v = row[0].asDouble();
        max_ts = row[1].asUInt64() / 1'000'000ULL; // ns → ms
        has = true;
      }
      questdb_query(base + "ASC LIMIT 1", [respond, point, max_v, max_ts, has](bool ok2, const Json::Value& root2) {
        double min_v = 0; uint64_t min_ts = 0; bool has2 = false;
        if (ok2 && root2.isMember("dataset") && root2["dataset"].isArray() && !root2["dataset"].empty()) {
          const Json::Value& row = root2["dataset"][0];
          min_v = row[0].asDouble();
          min_ts = row[1].asUInt64() / 1'000'000ULL;
          has2 = true;
        }
        // 该点当前活跃报警数（FR-ALARM 实时统计；查 PostgreSQL alarm_event 最新态）
        uint64_t pid = 0;
        try { pid = std::stoull(point); } catch (...) {}
        const std::string body = "{\"point\":" + point +
            ",\"max\":" + (has ? std::to_string(max_v) : "null") +
            ",\"maxT\":" + std::to_string(max_ts) +
            ",\"min\":" + (has2 ? std::to_string(min_v) : "null") +
            ",\"minT\":" + std::to_string(min_ts) +
            ",\"alarmCount\":" + std::to_string(pg_alarm_count(pid)) + "}";
        respond(k200OK, body);
      });
    });
  }

  // 画面配置只读 API（rt-gateway「画面配置只读 API」）：返回报警配置（阈值/优先级/搁置规则）
  void config(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(g_alarm_config);
    cb(r);
  }

  // 配置搜索（FR-CFG-04）：?q= 搜索点名/画面/报表/报警规则，返回分组命中
  void search(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    const std::string q = req->getParameter("q");
    std::string body = "{\"q\":\"" + q + "\",\"points\":[],\"screens\":[],\"reports\":[]}";
    if (g_pg && !q.empty()) {
      auto query = [&](const char* sql, const char* key) -> std::string {
        PGresult* res = PQexec(g_pg, sql);
        std::string arr = "[]";
        if (res && PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
          arr = "[";
          for (int i = 0; i < PQntuples(res); i++) {
            if (i) arr += ",";
            arr += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) + ",\"name\":\"" + PQgetvalue(res, i, 1) + "\"}";
          }
          arr += "]";
        }
        if (res) PQclear(res);
        return arr;
      };
      const std::string like = "'%" + q + "%'";
      std::string p = query(("SELECT id, name FROM point WHERE name ILIKE " + like + " LIMIT 20").c_str(), "points");
      std::string s = query(("SELECT id, name FROM gfx_screen WHERE name ILIKE " + like + " LIMIT 20").c_str(), "screens");
      std::string rp = query(("SELECT id, name FROM report WHERE name ILIKE " + like + " LIMIT 20").c_str(), "reports");
      body = "{\"q\":\"" + q + "\",\"points\":" + p + ",\"screens\":" + s + ",\"reports\":" + rp + "}";
    }
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 当前生效发布包版本（FR-ENG-05 画面显示当前版本号；FR-ASSET-04 版本可见）
  void config_version(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody("{\"version\":\"" + g_config_version + "\"}");
    cb(r);
  }

  // 维护模式（FR-OPS-08）：GET 查询状态，POST 切换（即时生效项之一，FR-OPS-12 列明可即时生效）
  void ops_maintenance(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    if (req->getMethod() == Post) {
      // 切换：body {"enabled": true/false}，持久化 release/maintenance.json，记录审计
      Json::Value root;
      Json::CharReaderBuilder rb;
      std::string errs;
      std::istringstream js(std::string(req->getBody()));
      if (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("enabled"))
        g_maintenance = root["enabled"].asBool();
      std::ofstream f("D:/RW/ilrm/release/maintenance.json");
      if (f) f << "{\"enabled\":" << (g_maintenance ? "true" : "false") << "}";
      audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), 0,
            static_cast<uint8_t>(ilrm::audit::Result::Success));
    }
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody("{\"maintenance\":" + std::string(g_maintenance ? "true" : "false") + "}");
    cb(r);
  }

  // 日志查询（FR-OPS-03）：读进程日志文件，按关键字过滤，返回最近 N 行（text/plain）
  void ops_logs(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    const std::string file = req->getParameter("file");   // 进程名（uns_edge/hist_writer/gateway/alarm_engine）
    const std::string q = req->getParameter("q");         // 过滤关键字（空=全部）
    const std::string name = file.empty() ? "gateway" : file;
    const std::string path = "D:/RW/ilrm/build/logs/" + name + ".log";
    std::ifstream f(path);
    std::string body;
    std::string line;
    int shown = 0;
    while (std::getline(f, line) && shown < 200) {        // 最多返回 200 行
      if (!q.empty() && line.find(q) == std::string::npos) continue;
      body += line + "\n";
      shown++;
    }
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_TEXT_PLAIN);
    r->setBody(body.empty() ? ("（无日志，进程=" + name + "）") : body);
    cb(r);
  }

  // 组态画面列表（FR-CFG-01 列表/筛选）：查 gfx_screen（不返回作废 retired）
  void gfx_list(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    std::string body = "{\"screens\":[";
    if (g_pg) {
      PGresult* res = PQexec(g_pg,
          "SELECT id, name, version, status FROM gfx_screen WHERE status <> 'retired' ORDER BY id");
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          if (!first) body += ",";
          first = false;
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"name\":\"" + PQgetvalue(res, i, 1) + "\"" +
                  ",\"version\":" + std::string(PQgetvalue(res, i, 2)) +
                  ",\"status\":\"" + PQgetvalue(res, i, 3) + "\"}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 组态画面保存草稿（FR-CFG-01 创建/修改：按 name upsert，版本号 +1，保留 status）
  void gfx_save(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("name") || !root.isMember("screen_json")) {
      respond(k400BadRequest, "{\"error\":\"name/screen_json required\"}");
      return;
    }
    const std::string name = root["name"].asString();
    const std::string json = root["screen_json"].asString();
    // upsert：存在则版本+1 更新，否则插入（draft）
    char sql[512];
    std::snprintf(sql, sizeof sql,
        "INSERT INTO gfx_screen(name, version, screen_json, status) VALUES ('%s', 1, '%s', 'draft') "
        "ON CONFLICT (name) DO UPDATE SET screen_json = EXCLUDED.screen_json, version = gfx_screen.version + 1, updated_at = now()",
        name.c_str(), json.c_str());
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), 0,
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 发布画面（FR-ENG-05：后台编辑 → 发布 → 前台生效）：status draft → published
  void gfx_publish(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    // FR-CFG-07 发布记录：发布人（?by=，生产从 JWT sub）+ 发布时间 published_at
    const std::string by = req->getParameter("by").empty() ? "unknown" : req->getParameter("by");
    char sql[300];
    std::snprintf(sql, sizeof sql,
        "UPDATE gfx_screen SET status='published', published_by='%s', published_at=now(), updated_at=now() WHERE id=%llu",
        by.c_str(), static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(id),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 前台读取已发布画面（FR-ENG-05 前台只读运行态，仅返回 published 版本）
  void gfx_published(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    PGresult* res = PQexec(g_pg,
        "SELECT screen_json FROM gfx_screen WHERE status='published' ORDER BY updated_at DESC LIMIT 1");
    if (res && PQntuples(res) > 0) respond(k200OK, PQgetvalue(res, 0, 0));
    else respond(k200OK, "{\"cells\":[]}");
    if (res) PQclear(res);
  }

  // 画面发布前校验（FR-CFG-06）：检查画面绑定的 pointId 是否存在于 point 表，返回缺失列表
  void gfx_validate(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    char sql[128];
    std::snprintf(sql, sizeof sql, "SELECT screen_json FROM gfx_screen WHERE id=%llu",
        static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (!res || PQntuples(res) == 0) { if (res) PQclear(res); respond(k404NotFound, "{\"error\":\"not found\"}"); return; }
    const std::string json = PQgetvalue(res, 0, 0);
    PQclear(res);
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(json);
    std::vector<uint64_t> missing;
    if (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("cells")) {
      for (const auto& cell : root["cells"]) {
        if (!cell.isMember("data") || !cell["data"].isMember("pointId")) continue;
        const uint64_t pid = cell["data"]["pointId"].asUInt64();
        if (pid == 0) continue;
        char q[128];
        std::snprintf(q, sizeof q, "SELECT 1 FROM point WHERE id=%llu", static_cast<unsigned long long>(pid));
        PGresult* pr = PQexec(g_pg, q);
        const bool exists = (pr && PQntuples(pr) > 0);
        if (pr) PQclear(pr);
        if (!exists) missing.push_back(pid);
      }
    }
    std::string body = "{\"ok\":" + std::string(missing.empty() ? "true" : "false") + ",\"missing\":[";
    for (size_t i = 0; i < missing.size(); i++) {
      if (i) body += ",";
      body += std::to_string(missing[i]);
    }
    body += "]}";
    respond(k200OK, body);
  }

  // 画面差异比较（FR-CFG-02）：草稿 vs 已发布的 cells 差异（数量 + 绑定 pointId 增删）
  void gfx_diff(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    char sql[128];
    std::snprintf(sql, sizeof sql, "SELECT screen_json FROM gfx_screen WHERE id=%llu", static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    std::string draft;
    if (res && PQntuples(res) > 0) draft = PQgetvalue(res, 0, 0);
    if (res) PQclear(res);
    PGresult* pres = PQexec(g_pg, "SELECT screen_json FROM gfx_screen WHERE status='published' ORDER BY updated_at DESC LIMIT 1");
    std::string published;
    if (pres && PQntuples(pres) > 0) published = PQgetvalue(pres, 0, 0);
    if (pres) PQclear(pres);
    auto extract_point_ids = [](const std::string& js) {
      std::vector<uint64_t> ids;
      Json::Value root;
      Json::CharReaderBuilder rb;
      std::string errs;
      std::istringstream s(js);
      if (Json::parseFromStream(rb, s, &root, &errs) && root.isMember("cells")) {
        for (const auto& c : root["cells"]) {
          if (c.isMember("data") && c["data"].isMember("pointId")) {
            const uint64_t p = c["data"]["pointId"].asUInt64();
            if (p) ids.push_back(p);
          }
        }
      }
      std::sort(ids.begin(), ids.end());
      return ids;
    };
    const auto d = extract_point_ids(draft);
    const auto p = extract_point_ids(published);
    // 差异：published 有而 draft 无 = removed；draft 有而 published 无 = added
    size_t removed = 0, added = 0;
    for (const uint64_t x : p) if (!std::binary_search(d.begin(), d.end(), x)) removed++;
    for (const uint64_t x : d) if (!std::binary_search(p.begin(), p.end(), x)) added++;
    respond(k200OK, "{\"draftPoints\":" + std::to_string(d.size()) +
        ",\"publishedPoints\":" + std::to_string(p.size()) +
        ",\"added\":" + std::to_string(added) +
        ",\"removed\":" + std::to_string(removed) + "}");
  }

  // 画面作废/恢复（FR-CFG-01 作废非物理删除，可恢复）
  void gfx_retire(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    const std::string status = (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("status"))
        ? root["status"].asString() : "retired";
    char sql[128];
    std::snprintf(sql, sizeof sql, "UPDATE gfx_screen SET status='%s', updated_at=now() WHERE id=%llu",
        (status == "active" ? "draft" : "retired"), static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(id),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 点表保存（创建/修改，按 id upsert；FR-CFG 点表域 + FR-ASSET-02）
  void meta_point_save(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("id") || !root.isMember("name") || !root.isMember("value_type")) {
      respond(k400BadRequest, "{\"error\":\"id/name/value_type required\"}");
      return;
    }
    const uint64_t pid = root["id"].asUInt64();
    const std::string name = root["name"].asString();
    const std::string unit = root.get("unit", "").asString();
    const std::string vtype = root["value_type"].asString();
    const auto num = [&](const char* k) { return root.isMember(k) && root[k].isNumeric() ? std::to_string(root[k].asDouble()) : "NULL"; };
    char sql[512];
    std::snprintf(sql, sizeof sql,
        "INSERT INTO point(id, name, unit, value_type, raw_low, raw_high) VALUES (%llu,'%s','%s','%s',%s,%s) "
        "ON CONFLICT (id) DO UPDATE SET name=EXCLUDED.name, unit=EXCLUDED.unit, value_type=EXCLUDED.value_type, raw_low=EXCLUDED.raw_low, raw_high=EXCLUDED.raw_high",
        static_cast<unsigned long long>(pid), name.c_str(), unit.c_str(), vtype.c_str(),
        num("raw_low").c_str(), num("raw_high").c_str());
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    // FR-ASSET-04 点表不可变版本：每次修改 INSERT 一条版本快照，画面显示版本号
    char vsql[600];
    std::snprintf(vsql, sizeof vsql,
        "INSERT INTO point_version(point_id, version, snapshot_json) "
        "SELECT %llu, COALESCE((SELECT MAX(version) FROM point_version WHERE point_id=%llu),0)+1, "
        "'{\"name\":\"%s\",\"unit\":\"%s\",\"value_type\":\"%s\",\"raw_low\":%s,\"raw_high\":%s}'",
        static_cast<unsigned long long>(pid), static_cast<unsigned long long>(pid),
        name.c_str(), unit.c_str(), vtype.c_str(), num("raw_low").c_str(), num("raw_high").c_str());
    PGresult* vres = PQexec(g_pg, vsql);
    if (vres) PQclear(vres);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(pid),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 点表作废/恢复（FR-CFG-01 作废非物理删除）
  void meta_point_retire(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    const std::string status = (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("status"))
        ? root["status"].asString() : "retired";
    char sql[128];
    std::snprintf(sql, sizeof sql, "UPDATE point SET status='%s' WHERE id=%llu",
        (status == "active" ? "active" : "retired"), static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(id),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 画面复制（FR-CFG-05 复制配置骨架 + 复制画面为新草稿）
  void gfx_copy(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    char sql[256];
    std::snprintf(sql, sizeof sql,
        "INSERT INTO gfx_screen(name, version, screen_json, status) "
        "SELECT name || '_副本', 1, screen_json, 'draft' FROM gfx_screen WHERE id=%llu",
        static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(id),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 报警规则列表（FR-CFG 报警域）：查 alarm_rule（含作废，前端筛选）
  void alarm_rules(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    std::string body = "{\"rules\":[";
    if (g_pg) {
      PGresult* res = PQexec(g_pg,
          "SELECT id, point_id, kind, setpoint, deadband, on_delay_ms, off_delay_ms, priority, requires_ack, area, target_state, status FROM alarm_rule ORDER BY id");
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          if (!first) body += ",";
          first = false;
          const auto fmt = [&](int c, const char* nul) { return PQgetisnull(res, i, c) ? nul : PQgetvalue(res, i, c); };
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"pointId\":" + std::string(PQgetvalue(res, i, 1)) +
                  ",\"kind\":\"" + PQgetvalue(res, i, 2) + "\"" +
                  ",\"setpoint\":" + fmt(3, "null") +
                  ",\"deadband\":" + fmt(4, "0") +
                  ",\"onDelayMs\":" + std::string(PQgetvalue(res, i, 5)) +
                  ",\"offDelayMs\":" + std::string(PQgetvalue(res, i, 6)) +
                  ",\"priority\":" + std::string(PQgetvalue(res, i, 7)) +
                  ",\"requiresAck\":" + std::string(PQgetvalue(res, i, 8)) +
                  ",\"area\":\"" + fmt(9, "") + "\"" +
                  ",\"targetState\":" + fmt(10, "null") +
                  ",\"status\":\"" + PQgetvalue(res, i, 11) + "\"}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 报警规则保存（创建/修改，按 id upsert 或新建；FR-CFG 报警域）
  void alarm_rule_save(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("pointId") || !root.isMember("kind")) {
      respond(k400BadRequest, "{\"error\":\"pointId/kind required\"}");
      return;
    }
    const uint64_t pid = root["pointId"].asUInt64();
    const std::string kind = root["kind"].asString();
    const auto num = [&](const char* k, const char* d) { return root.isMember(k) && root[k].isNumeric() ? std::to_string(root[k].asDouble()) : d; };
    const std::string area = root.get("area", "").asString();
    const bool ack = root.get("requiresAck", true).asBool();
    char sql[600];
    if (root.isMember("id") && root["id"].asUInt64() > 0) {
      const uint64_t id = root["id"].asUInt64();
      std::snprintf(sql, sizeof sql,
          "UPDATE alarm_rule SET point_id=%llu, kind='%s', setpoint=%s, deadband=%s, on_delay_ms=%s, off_delay_ms=%s, priority=%s, requires_ack=%s, area='%s', target_state=%s WHERE id=%llu",
          static_cast<unsigned long long>(pid), kind.c_str(), num("setpoint", "0").c_str(), num("deadband", "0").c_str(),
          num("onDelayMs", "0").c_str(), num("offDelayMs", "0").c_str(), num("priority", "0").c_str(),
          ack ? "true" : "false", area.c_str(), num("targetState", "0").c_str(), static_cast<unsigned long long>(id));
    } else {
      std::snprintf(sql, sizeof sql,
          "INSERT INTO alarm_rule(point_id, kind, setpoint, deadband, on_delay_ms, off_delay_ms, priority, requires_ack, area, target_state) VALUES (%llu,'%s',%s,%s,%s,%s,%s,%s,'%s',%s)",
          static_cast<unsigned long long>(pid), kind.c_str(), num("setpoint", "0").c_str(), num("deadband", "0").c_str(),
          num("onDelayMs", "0").c_str(), num("offDelayMs", "0").c_str(), num("priority", "0").c_str(),
          ack ? "true" : "false", area.c_str(), num("targetState", "0").c_str());
    }
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(pid),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 报警规则作废/恢复（FR-CFG-01）
  void alarm_rule_retire(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    const std::string status = (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("status"))
        ? root["status"].asString() : "retired";
    char sql[128];
    std::snprintf(sql, sizeof sql, "UPDATE alarm_rule SET status='%s' WHERE id=%llu",
        (status == "active" ? "active" : "retired"), static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(id),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // SPA fallback：仅「已知前端路由」（无扩展名、非 /api /assets /realtime.proto）回落 index.html
  void spa_fallback(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto r = HttpResponse::newFileResponse("D:/RW/ilrm/frontend/dist/index.html");
    cb(r);
  }

  // 资产树（FR-ASSET-01：ISA-95 六级层级 enterprise/site/area/work_center/unit/equipment）
  void assets(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    std::string body = "{\"assets\":[";
    if (g_pg) {
      PGresult* res = PQexec(g_pg, "SELECT id, name, level, parent_id, version FROM asset ORDER BY id");
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          if (!first) body += ",";
          first = false;
          const auto fmt = [&](int c) { return PQgetisnull(res, i, c) ? std::string("null") : std::string(PQgetvalue(res, i, c)); };
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"name\":\"" + PQgetvalue(res, i, 1) + "\"" +
                  ",\"level\":\"" + PQgetvalue(res, i, 2) + "\"" +
                  ",\"parentId\":" + fmt(3) +
                  ",\"version\":" + std::string(PQgetvalue(res, i, 4)) + "}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // ISA-95 JSON 派生树（FR-UNS-03）：从 asset 层级递归生成树（受控桥生成，供 UNS 消费）
  void assets_tree(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    struct Node { std::string name, level; std::vector<uint64_t> children; };
    std::unordered_map<uint64_t, Node> nodes;
    std::vector<uint64_t> roots;
    PGresult* res = PQexec(g_pg, "SELECT id, name, level, parent_id FROM asset ORDER BY id");
    if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
      for (int i = 0; i < PQntuples(res); i++) {
        const uint64_t id = std::atoll(PQgetvalue(res, i, 0));
        Node n;
        n.name = PQgetvalue(res, i, 1);
        n.level = PQgetvalue(res, i, 2);
        nodes[id] = std::move(n);
      }
      for (int i = 0; i < PQntuples(res); i++) {
        const uint64_t id = std::atoll(PQgetvalue(res, i, 0));
        if (PQgetisnull(res, i, 3)) { roots.push_back(id); }
        else { nodes[std::atoll(PQgetvalue(res, i, 3))].children.push_back(id); }
      }
    }
    if (res) PQclear(res);
    std::string body = "[";
    std::function<void(uint64_t)> emit = [&](uint64_t id) {
      const Node& n = nodes[id];
      body += "{\"name\":\"" + n.name + "\",\"level\":\"" + n.level + "\",\"children\":[";
      bool first = true;
      for (const uint64_t c : n.children) { if (!first) body += ","; first = false; emit(c); }
      body += "]}";
    };
    bool first = true;
    for (const uint64_t r : roots) { if (!first) body += ","; first = false; emit(r); }
    body += "]";
    respond(k200OK, body);
  }

  // 资产改名（FR-ASSET-01：改名生成新版本，不覆盖；INSERT asset_version 记录）
  void asset_rename(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("newName")) {
      respond(k400BadRequest, "{\"error\":\"newName required\"}");
      return;
    }
    const std::string new_name = root["newName"].asString();
    // 旧名 + 旧版本
    PGresult* res = PQexec(g_pg, ("SELECT name, version FROM asset WHERE id=" + std::to_string(id)).c_str());
    if (!res || PQntuples(res) == 0) { if (res) PQclear(res); respond(k404NotFound, "{\"error\":\"not found\"}"); return; }
    const std::string old_name = PQgetvalue(res, 0, 0);
    const int old_ver = std::atoi(PQgetvalue(res, 0, 1));
    PQclear(res);
    // 记录版本
    char vsql[512];
    std::snprintf(vsql, sizeof vsql,
        "INSERT INTO asset_version(asset_id, version, old_name, new_name) VALUES (%llu, %d, '%s', '%s')",
        static_cast<unsigned long long>(id), old_ver, old_name.c_str(), new_name.c_str());
    PGresult* vres = PQexec(g_pg, vsql);
    if (vres) PQclear(vres);
    // 更新名称 + 版本
    char usql[256];
    std::snprintf(usql, sizeof usql, "UPDATE asset SET name='%s', version=%d WHERE id=%llu",
        new_name.c_str(), old_ver + 1, static_cast<unsigned long long>(id));
    PGresult* ures = PQexec(g_pg, usql);
    if (ures) PQclear(ures);
    respond(k200OK, "{\"ok\":true,\"version\":" + std::to_string(old_ver + 1) + "}");
  }

  // 点表列表（FR-CFG 点表域 + FR-ASSET）：查 meta.point（工程点表，非实时快照）
  void meta_points(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    std::string body = "{\"points\":[";
    if (g_pg) {
      PGresult* res = PQexec(g_pg,
          "SELECT id, name, unit, value_type, raw_low, raw_high FROM point ORDER BY id");
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          if (!first) body += ",";
          first = false;
          const auto fmt = [&](int c, const char* nul) { return PQgetisnull(res, i, c) ? nul : PQgetvalue(res, i, c); };
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"name\":\"" + PQgetvalue(res, i, 1) + "\"" +
                  ",\"unit\":\"" + fmt(2, "") + "\"" +
                  ",\"type\":\"" + PQgetvalue(res, i, 3) + "\"" +
                  ",\"rawLow\":" + fmt(4, "null") +
                  ",\"rawHigh\":" + fmt(5, "null") + "}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 点表导出（FR-ASSET-05）：?format=csv|json（UTF-8，含 id/name/unit/value_type/raw_low/raw_high）
  void meta_points_export(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    const bool csv = (req->getParameter("format") == "csv");
    std::string body = csv ? "id,name,unit,value_type,raw_low,raw_high\n" : "{\"points\":[";
    bool first = true;
    if (g_pg) {
      PGresult* res = PQexec(g_pg, "SELECT id, name, unit, value_type, raw_low, raw_high FROM point ORDER BY id");
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          const auto fmt = [&](int c) { return PQgetisnull(res, i, c) ? std::string("") : std::string(PQgetvalue(res, i, c)); };
          if (csv) {
            body += std::string(PQgetvalue(res, i, 0)) + "," + PQgetvalue(res, i, 1) + "," + fmt(2) + "," +
                    PQgetvalue(res, i, 3) + "," + fmt(4) + "," + fmt(5) + "\n";
          } else {
            if (!first) body += ",";
            first = false;
            body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                    ",\"name\":\"" + PQgetvalue(res, i, 1) + "\"" +
                    ",\"unit\":\"" + fmt(2) + "\"" +
                    ",\"value_type\":\"" + PQgetvalue(res, i, 3) + "\"" +
                    ",\"raw_low\":" + (fmt(4).empty() ? "null" : fmt(4)) +
                    ",\"raw_high\":" + (fmt(5).empty() ? "null" : fmt(5)) + "}";
          }
        }
      }
      if (res) PQclear(res);
    }
    if (!csv) body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(csv ? CT_TEXT_PLAIN : CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 点表导入（FR-ASSET-05 / FR-CFG-03）：先报告差异（新增/修改/不变），不直接写库，由前端确认后再保存
  void meta_points_import(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("points")) {
      respond(k400BadRequest, "{\"error\":\"points required\"}");
      return;
    }
    // 现有点表（id → name|unit|value_type）
    std::unordered_map<uint64_t, std::string> existing;
    PGresult* res = PQexec(g_pg, "SELECT id, name, unit, value_type FROM point");
    if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
      for (int i = 0; i < PQntuples(res); i++) {
        existing[static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 0)))] = std::string(PQgetvalue(res, i, 1)) + "|" +
            (PQgetisnull(res, i, 2) ? "" : PQgetvalue(res, i, 2)) + "|" + PQgetvalue(res, i, 3);
      }
    }
    if (res) PQclear(res);
    int added = 0, modified = 0, unchanged = 0;
    for (const auto& p : root["points"]) {
      const uint64_t id = p["id"].asUInt64();
      const std::string sig = p.get("name", "").asString() + "|" + p.get("unit", "").asString() + "|" + p.get("value_type", "double").asString();
      const auto it = existing.find(id);
      if (it == existing.end()) added++;
      else if (it->second != sig) modified++;
      else unchanged++;
    }
    respond(k200OK, "{\"added\":" + std::to_string(added) +
        ",\"modified\":" + std::to_string(modified) +
        ",\"unchanged\":" + std::to_string(unchanged) + "}");
  }

  // 报表列表（FR-RPT）：查 report 表
  void reports(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    std::string body = "{\"reports\":[";
    if (g_pg) {
      PGresult* res = PQexec(g_pg, "SELECT id, name, version, status FROM report ORDER BY id");
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          if (!first) body += ",";
          first = false;
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"name\":\"" + PQgetvalue(res, i, 1) + "\"" +
                  ",\"version\":" + std::string(PQgetvalue(res, i, 2)) +
                  ",\"status\":\"" + PQgetvalue(res, i, 3) + "\"}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 报表保存（FR-RPT-06 模板版本化：按 name upsert，版本 +1）
  void report_save(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("name") || !root.isMember("template")) {
      respond(k400BadRequest, "{\"error\":\"name/template required\"}");
      return;
    }
    const std::string name = root["name"].asString();
    Json::StreamWriterBuilder wb;
    const std::string tmpl = Json::writeString(wb, root["template"]);
    char sql[600];
    std::snprintf(sql, sizeof sql,
        "INSERT INTO report(name, template_json, version) VALUES ('%s', '%s', 1) "
        "ON CONFLICT (name) DO UPDATE SET template_json=EXCLUDED.template_json, version=report.version+1",
        name.c_str(), tmpl.c_str());
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    respond(k200OK, "{\"ok\":true}");
  }

  // 报表执行（FR-RPT：读模板 → 查每个点最新值+质量+单位 → 返回表格行）
  void report_run(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    char sql[128];
    std::snprintf(sql, sizeof sql, "SELECT name, template_json FROM report WHERE id=%llu", static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (!res || PQntuples(res) == 0) { if (res) PQclear(res); respond(k404NotFound, "{\"error\":\"not found\"}"); return; }
    const std::string name = PQgetvalue(res, 0, 0);
    const std::string tmpl = PQgetvalue(res, 0, 1);
    PQclear(res);
    Json::Value troot;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream tjs(tmpl);
    std::string title = name;
    std::vector<uint64_t> point_ids;
    // FR-RPT-02 条件样式：conditions 数组 [{pointId, min, max, style}]，命中时给该行加 style
    std::vector<Json::Value> conditions;
    if (Json::parseFromStream(rb, tjs, &troot, &errs)) {
      if (troot.isMember("title")) title = troot["title"].asString();
      for (const auto& p : troot.get("points", Json::Value(Json::arrayValue))) point_ids.push_back(p.asUInt64());
      for (const auto& c : troot.get("conditions", Json::Value(Json::arrayValue))) conditions.push_back(c);
    }
    // 查 QuestDB 历史最新值（FR-RPT-05 报表走历史 API，不绕内存快照）
    std::string in_list;
    for (size_t i = 0; i < point_ids.size(); i++) { if (i) in_list += ","; in_list += std::to_string(point_ids[i]); }
    const std::string qsql = "SELECT point_id, last(value_double) v FROM samples WHERE point_id IN (" + in_list + ") GROUP BY point_id";
    auto client = HttpClient::newHttpClient("http://47.100.177.44:9000");
    auto qreq = HttpRequest::newHttpRequest();
    qreq->setMethod(Get);
    qreq->setPath("/exec");
    qreq->setParameter("query", qsql);
    client->sendRequest(qreq, [respond, title, point_ids, conditions](ReqResult result, const HttpResponsePtr& resp) {
      if (result != ReqResult::Ok || !resp) { respond(k500InternalServerError, "{\"error\":\"questdb fail\"}"); return; }
      Json::Value root;
      Json::CharReaderBuilder rb;
      std::string errs;
      std::istringstream ss(std::string(resp->getBody()));
      std::unordered_map<uint64_t, double> latest;
      if (Json::parseFromStream(rb, ss, &root, &errs) && root.isMember("dataset")) {
        for (const auto& row : root["dataset"]) latest[row[0].asUInt64()] = row[1].asDouble();
      }
      // 查点表 name/unit（供报表行显示）
      std::unordered_map<uint64_t, std::pair<std::string, std::string>> meta;
      {
        PGresult* mr = PQexec(g_pg, "SELECT id, name, unit FROM point");
        if (mr && PQresultStatus(mr) == PGRES_TUPLES_OK) {
          for (int i = 0; i < PQntuples(mr); i++) {
            meta[static_cast<uint64_t>(std::atoll(PQgetvalue(mr, i, 0)))] =
                { PQgetvalue(mr, i, 1), PQgetisnull(mr, i, 2) ? "" : PQgetvalue(mr, i, 2) };
          }
        }
        if (mr) PQclear(mr);
      }
      std::string body = "{\"title\":\"" + title + "\",\"rows\":[";
      bool first = true;
      for (const uint64_t pid : point_ids) {
        const bool has_val = latest.count(pid) > 0;
        const double val = has_val ? latest[pid] : 0.0;
        const auto mit = meta.find(pid);
        const std::string pname = (mit != meta.end()) ? mit->second.first : ("p" + std::to_string(pid));
        const std::string unit = (mit != meta.end()) ? mit->second.second : "";
        // FR-RPT-02 条件样式：区间命中给 style
        std::string style = "";
        for (const auto& c : conditions) {
          if (c.isMember("pointId") && c["pointId"].asUInt64() == pid && has_val) {
            const bool in_min = !c.isMember("min") || val >= c["min"].asDouble();
            const bool in_max = !c.isMember("max") || val <= c["max"].asDouble();
            if (in_min && in_max) { style = c.get("style", "").asString(); break; }
          }
        }
        if (!first) body += ",";
        first = false;
        body += "{\"pointId\":" + std::to_string(pid) + ",\"name\":\"" + pname + "\",\"value\":" +
                (has_val ? std::to_string(val) : "null") + ",\"unit\":\"" + unit + "\",\"style\":\"" + style + "\"}";
      }
      body += "]}";
      respond(k200OK, body);
    });
  }

  // 数据字典列表（FR-CFG 字典域）：按 type 过滤，返回 code/name/extra/status（含作废，前端筛选）
  void dict_list(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    const std::string type = req->getParameter("type");
    std::string body = "{\"dicts\":[";
    if (g_pg) {
      std::string sql = "SELECT id, dict_type, code, name, extra, status FROM dict";
      if (!type.empty()) sql += " WHERE dict_type = '" + type + "'";
      sql += " ORDER BY dict_type, id";
      PGresult* res = PQexec(g_pg, sql.c_str());
      bool first = true;
      if (res && PQresultStatus(res) == PGRES_TUPLES_OK) {
        const int n = PQntuples(res);
        for (int i = 0; i < n; i++) {
          if (!first) body += ",";
          first = false;
          const auto fmt = [&](int c, const char* nul) { return PQgetisnull(res, i, c) ? nul : PQgetvalue(res, i, c); };
          body += "{\"id\":" + std::string(PQgetvalue(res, i, 0)) +
                  ",\"type\":\"" + PQgetvalue(res, i, 1) + "\"" +
                  ",\"code\":\"" + PQgetvalue(res, i, 2) + "\"" +
                  ",\"name\":\"" + PQgetvalue(res, i, 3) + "\"" +
                  ",\"extra\":\"" + fmt(4, "") + "\"" +
                  ",\"status\":\"" + PQgetvalue(res, i, 5) + "\"}";
        }
      }
      if (res) PQclear(res);
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 数据字典保存（创建/修改，按 dict_type+code upsert；FR-CFG-01）
  void dict_save(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    if (!Json::parseFromStream(rb, js, &root, &errs) || !root.isMember("type") || !root.isMember("code") || !root.isMember("name")) {
      respond(k400BadRequest, "{\"error\":\"type/code/name required\"}");
      return;
    }
    const std::string type = root["type"].asString();
    const std::string code = root["code"].asString();
    const std::string name = root["name"].asString();
    const std::string extra = root.get("extra", "").asString();
    char sql[512];
    std::snprintf(sql, sizeof sql,
        "INSERT INTO dict(dict_type, code, name, extra) VALUES ('%s','%s','%s','%s') "
        "ON CONFLICT (dict_type, code) DO UPDATE SET name=EXCLUDED.name, extra=EXCLUDED.extra",
        type.c_str(), code.c_str(), name.c_str(), extra.c_str());
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), 0,
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 数据字典作废/恢复（FR-CFG-01 作废非物理删除，可恢复）
  void dict_retire(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb, uint64_t id) {
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };
    if (!g_pg) { respond(k503ServiceUnavailable, "{\"error\":\"no db\"}"); return; }
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream js(std::string(req->getBody()));
    const std::string status = (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("status"))
        ? root["status"].asString() : "retired";
    char sql[128];
    std::snprintf(sql, sizeof sql, "UPDATE dict SET status='%s' WHERE id=%llu",
        (status == "active" ? "active" : "retired"), static_cast<unsigned long long>(id));
    PGresult* res = PQexec(g_pg, sql);
    if (res) PQclear(res);
    audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), static_cast<uint32_t>(id),
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    respond(k200OK, "{\"ok\":true}");
  }

  // 证书到期检查（FR-SEC-05 运行时触发）：返回剩余天数+级别；到期/即将到期记录审计
  void cert(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    const uint64_t na = cert_not_after_ns("D:/RW/ilrm/config/certs/server.crt");
    const uint64_t now = now_ns();
    const int64_t days = ilrm::security::expiry_days(na, now);
    const int level = ilrm::security::expiry_level(na, now, 30);
    if (level >= 2) {
      audit(static_cast<uint16_t>(ilrm::audit::Action::ConfigChange), 0,
            static_cast<uint8_t>(ilrm::audit::Result::Failure));
    }
    const std::string body = "{\"days\":" + std::to_string(days) + ",\"level\":" + std::to_string(level) + "}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 运维台/自监控指标（FR-OBS-01 指标集 + FR-OPS 服务状态）：
  // 返回网关健康、证书剩余天数、实时点数、WebSocket 客户端数、审计/报警计数、中间件端口状态。
  void ops(const HttpRequestPtr&, std::function<void(const HttpResponsePtr&)>&& cb) {
    // 证书剩余天数（FR-OBS-01 证书到期剩余天数）
    const uint64_t na = cert_not_after_ns("D:/RW/ilrm/config/certs/server.crt");
    const int64_t cert_days = ilrm::security::expiry_days(na, now_ns());

    // WebSocket 客户端数（FR-OBS-01 指标之一，加锁读取广播集合）
    size_t ws_clients = 0;
    { std::lock_guard<std::mutex> lk(g_ws_mu); ws_clients = g_ws_clients.size(); }

    // 报警事件总数（活跃态），审计事件数（内存环形缓冲）
    long alarm_total = 0;
    if (g_pg) {
      PGresult* res = PQexec(g_pg,
          "SELECT count(*) FROM (SELECT DISTINCT ON (point_id, kind) state FROM alarm_event "
          "ORDER BY point_id, kind, id DESC) t WHERE state IN ('UNACK','ACKED','SHELVED','RTNUN')");
      if (res && PQntuples(res) > 0) alarm_total = std::atol(PQgetvalue(res, 0, 0));
      if (res) PQclear(res);
    }

    // 时间偏差（FR-TIME-04：本机 UTC 与 PostgreSQL 云端 now() 的偏差，毫秒；>1000ms 触发时间质量降级报警）
    long time_drift_ms = 0;
    if (g_pg) {
      PGresult* res = PQexec(g_pg, "SELECT extract(epoch from now())*1000");
      if (res && PQntuples(res) > 0) {
        const long pg_ms = static_cast<long>(std::atoll(PQgetvalue(res, 0, 0)));
        const long local_ms = static_cast<long>(now_ns() / 1'000'000ULL);
        time_drift_ms = local_ms - pg_ms;
      }
      if (res) PQclear(res);
    }

    // 中间件端口探测（服务名 + 端口）
    const struct { const char* name; int port; } svcs[] = {
      {"QuestDB 主库", 9000}, {"QuestDB 备库", 9010}, {"PostgreSQL 主库", 5432},
      {"PostgreSQL 从库", 5433}, {"EMQX", 18083}, {"Keycloak", 8180},
    };

    std::string body = "{\"gateway\":\"ok\",\"version\":\"" + g_config_version + "\"," +
        "\"maintenance\":" + std::string(g_maintenance ? "true" : "false") +
        ",\"certDays\":" + std::to_string(cert_days) +
        ",\"timeDriftMs\":" + std::to_string(time_drift_ms) +
        ",\"diskFreeGB\":" + std::to_string(static_cast<int>(disk_free_gb())) +
        ",\"msgRate\":" + std::to_string(g_msg_count.load() - g_msg_count_prev.load()) +
        ",\"queueDepth\":" + std::to_string(g_bcast_q.size()) +
        ",\"dropCount\":" + std::to_string(g_drop_count.load()) +
        ",\"restartCount\":1" +
        ",\"clockJump\":" + std::to_string(static_cast<int>(g_clock.observe(now_ns()))) +
        ",\"points\":" + std::to_string(g_snapshot.all().size()) +
        ",\"wsClients\":" + std::to_string(ws_clients) +
        ",\"sessions\":[";
    {
      // 在线会话详情（FR-OPS-09：谁/哪台/连接时刻）
      std::lock_guard<std::mutex> lk(g_session_mu);
      bool first = true;
      for (const auto& [wsp, info] : g_sessions) {
        if (!first) body += ",";
        first = false;
        body += "{\"peer\":\"" + info.peer + "\",\"connectedAtNs\":" + std::to_string(info.connected_at_ns) + "}";
      }
    }
    body += "]" + std::string("") +
        ",\"auditEvents\":" + std::to_string(g_audit.size()) +
        ",\"alarmEvents\":" + std::to_string(alarm_total) + ",\"services\":[";
    for (size_t i = 0; i < sizeof(svcs) / sizeof(svcs[0]); i++) {
      if (i) body += ",";
      body += "{\"name\":\"" + std::string(svcs[i].name) + "\",\"up\":" +
              (port_open("47.100.177.44", svcs[i].port) ? "true" : "false") + "}";
    }
    body += "]}";
    auto r = HttpResponse::newHttpResponse();
    r->setStatusCode(k200OK);
    r->setContentTypeCode(CT_APPLICATION_JSON);
    r->setBody(body);
    cb(r);
  }

  // 历史查询：查 QuestDB（/exec），并把列式 dataset 变换为前端 {points,rows:[{t,v:[...]}]}
  void history(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    audit(static_cast<uint16_t>(ilrm::audit::Action::Query), 0,
          static_cast<uint8_t>(ilrm::audit::Result::Success));
    const std::string points = req->getParameter("points");
    const std::string from = req->getParameter("from");
    const std::string to = req->getParameter("to");

    // 解析点列表
    std::vector<uint64_t> plist;
    {
      size_t start = 0;
      while (start <= points.size()) {
        const size_t comma = points.find(',', start);
        const std::string tok = points.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        if (!tok.empty()) plist.push_back(std::stoull(tok));
        if (comma == std::string::npos) break;
        start = comma + 1;
      }
    }
    std::string in_list;
    for (size_t i = 0; i < plist.size(); i++) { if (i) in_list += ","; in_list += std::to_string(plist[i]); }

    // 按时间戳对齐：ts(ms) → point_id → 值字符串
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_APPLICATION_JSON);
      r->setBody(body);
      cb(r);
    };

    // 前端 from/to 为纳秒；QuestDB 指定时间戳 ts 为微秒（ILP 纳秒写入被 QuestDB 截断为微秒）
    uint64_t from_ns = 0, to_ns = 0;
    try {
      if (!from.empty()) from_ns = std::stoull(from);
      if (!to.empty()) to_ns = std::stoull(to);
    } catch (...) {
      respond(k400BadRequest, "{\"points\":[],\"rows\":[]}");
      return;
    }
    const uint64_t from_us = from_ns / 1000ULL;
    const uint64_t to_us = to_ns / 1000ULL;
    const std::string sql = "SELECT CAST(ts AS LONG) AS ts, point_id, value_double, value_bool, value_long FROM samples "
                            "WHERE point_id IN (" + in_list + ") AND ts >= " + std::to_string(from_us) +
                            " AND ts <= " + std::to_string(to_us) + " ORDER BY ts";

    auto client = HttpClient::newHttpClient("http://47.100.177.44:9000");
    auto qreq = HttpRequest::newHttpRequest();
    qreq->setMethod(Get);
    qreq->setPath("/exec");
    qreq->setParameter("query", sql);
    client->sendRequest(qreq, [respond, plist](ReqResult result, const HttpResponsePtr& resp) {
      if (result != ReqResult::Ok || !resp) { respond(k500InternalServerError, "{}"); return; }

      Json::Value root;
      Json::CharReaderBuilder rbuilder;
      std::string errs;
      std::istringstream ss(std::string(resp->getBody()));
      if (!Json::parseFromStream(rbuilder, ss, &root, &errs)) { respond(k500InternalServerError, "{}"); return; }
      if (!root.isMember("dataset") || !root["dataset"].isArray()) { respond(k200OK, "{\"points\":[],\"rows\":[]}"); return; }

      const Json::Value& ds = root["dataset"];
      // dataset 是行主序：每行 [ts, point_id, value_double, value_bool, value_long]
      std::map<uint64_t, std::unordered_map<uint64_t, std::string>> by_ts;
      const Json::ArrayIndex n = ds.size();
      for (Json::ArrayIndex i = 0; i < n; i++) {
        const Json::Value& row = ds[i];
        const uint64_t ts = row[0].asUInt64();  // ns
        const uint64_t pid = row[1].asUInt64();
        std::string v = "null";
        if (row[2].isNumeric()) v = row[2].asString();                     // 模拟量 double
        else if (row[3].isBool()) v = row[3].asBool() ? "1" : "0";         // 数字量 bool
        else if (row[4].isNumeric()) v = std::to_string(row[4].asInt64()); // int64
        by_ts[ts][pid] = v;
      }

      std::string rows;
      bool first_row = true;
      for (const auto& [ts, pmap] : by_ts) {
        if (!first_row) rows += ",";
        first_row = false;
        rows += "{\"t\":" + std::to_string(ts / 1000ULL) + ",\"v\":[";  // ts 为微秒 → 毫秒
        for (size_t j = 0; j < plist.size(); j++) {
          if (j) rows += ",";
          auto it = pmap.find(plist[j]);
          rows += (it != pmap.end()) ? it->second : "null";
        }
        rows += "]}";
      }
      std::string body = "{\"points\":[";
      for (size_t j = 0; j < plist.size(); j++) { if (j) body += ","; body += std::to_string(plist[j]); }
      // FR-HIST-04 截断标记：结果时间点数超上限时 truncated=true（前端提示查询窗口过大）
      body += "],\"truncated\":" + std::string(by_ts.size() > 10000 ? "true" : "false") +
              ",\"rows\":[" + rows + "]}";
      respond(k200OK, body);
    });
  }

  // 历史导出 CSV（FR-HIST-06）：?points=&from=&to=，返回 CSV（时间戳 + 各点值）
  void history_export(const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& cb) {
    const std::string points = req->getParameter("points");
    const std::string from = req->getParameter("from");
    const std::string to = req->getParameter("to");
    std::vector<uint64_t> plist;
    size_t start = 0;
    while (start <= points.size()) {
      const size_t comma = points.find(',', start);
      const std::string tok = points.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
      if (!tok.empty()) plist.push_back(std::stoull(tok));
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
    std::string in_list;
    for (size_t i = 0; i < plist.size(); i++) { if (i) in_list += ","; in_list += std::to_string(plist[i]); }
    auto respond = [cb](drogon::HttpStatusCode code, const std::string& body) {
      auto r = HttpResponse::newHttpResponse();
      r->setStatusCode(code);
      r->setContentTypeCode(CT_TEXT_PLAIN);
      r->setBody(body);
      cb(r);
    };
    uint64_t from_ns = 0, to_ns = 0;
    try { if (!from.empty()) from_ns = std::stoull(from); if (!to.empty()) to_ns = std::stoull(to); }
    catch (...) { respond(k400BadRequest, "bad range"); return; }
    const std::string sql = "SELECT CAST(ts AS LONG) AS ts, point_id, value_double, value_bool, value_long FROM samples "
                            "WHERE point_id IN (" + in_list + ") AND ts >= " + std::to_string(from_ns / 1000ULL) +
                            " AND ts <= " + std::to_string(to_ns / 1000ULL) + " ORDER BY ts";
    auto client = HttpClient::newHttpClient("http://47.100.177.44:9000");
    auto qreq = HttpRequest::newHttpRequest();
    qreq->setMethod(Get);
    qreq->setPath("/exec");
    qreq->setParameter("query", sql);
    client->sendRequest(qreq, [respond, plist](ReqResult result, const HttpResponsePtr& resp) {
      if (result != ReqResult::Ok || !resp) { respond(k500InternalServerError, "query failed"); return; }
      Json::Value root;
      Json::CharReaderBuilder rb;
      std::string errs;
      std::istringstream ss(std::string(resp->getBody()));
      if (!Json::parseFromStream(rb, ss, &root, &errs)) { respond(k500InternalServerError, "parse failed"); return; }
      // CSV：首行 header（timestamp, point1, point2...），按 ts 归并
      std::string csv = "timestamp";
      for (const auto pid : plist) csv += ",p" + std::to_string(pid);
      csv += "\n";
      std::map<uint64_t, std::unordered_map<uint64_t, std::string>> by_ts;
      if (root.isMember("dataset") && root["dataset"].isArray()) {
        for (const auto& row : root["dataset"]) {
          const uint64_t ts = row[0].asUInt64();
          const uint64_t pid = row[1].asUInt64();
          std::string v;
          if (row[2].isNumeric()) v = row[2].asString();
          else if (row[3].isBool()) v = row[3].asBool() ? "1" : "0";
          else if (row[4].isNumeric()) v = std::to_string(row[4].asInt64());
          by_ts[ts][pid] = v;
        }
      }
      for (const auto& [ts, pmap] : by_ts) {
        csv += std::to_string(ts);
        for (const auto pid : plist) {
          const auto it = pmap.find(pid);
          csv += "," + (it != pmap.end() ? it->second : "");
        }
        csv += "\n";
      }
      respond(k200OK, csv);
    });
  }
};

// ---- WebSocket 控制器 ----
class RealtimeWS : public WebSocketController<RealtimeWS> {
public:
  void handleNewConnection(const HttpRequestPtr&, const WebSocketConnectionPtr& ws) override {
    {
      std::lock_guard<std::mutex> lk(g_ws_mu);
      g_ws_clients.insert(ws);
    }
    {
      // 记录在线会话（FR-OPS-09：谁/哪台）
      std::lock_guard<std::mutex> lk(g_session_mu);
      g_sessions[ws] = SessionInfo{ ws->peerAddr().toIpPort(), now_ns() };
    }
    // 先发快照（FR-RT-02 二进制 Protobuf 帧：Frame{SNAPSHOT, payload=Snapshot 序列化}）
    const std::string bin = make_frame(ilrm::rt::Frame::SNAPSHOT, g_snapshot.all()).SerializeAsString();
    ws->send(bin.data(), bin.size(), WebSocketMessageType::Binary);
  }

  void handleNewMessage(const WebSocketConnectionPtr& ws, std::string&& msg, const WebSocketMessageType& type) override {
    // FR-RT-05 订阅点上限裁决：解析客户端 SubscribeRequest（二进制 Protobuf），
    // 超限返回 SubscribeAck{ok=false, reject_reason}，否则接受并回 SUBACK 帧。
    if (type != WebSocketMessageType::Binary) return;
    ilrm::rt::SubscribeRequest req;
    if (!req.ParseFromString(msg)) return;   // 非订阅请求（如后续扩展）忽略
    constexpr uint32_t kMaxPoints = 10000;   // 订阅上限（对齐前端 MAX_POINTS，FR-RT-05）
    ilrm::rt::SubscribeAck ack;
    if (req.point_ids_size() > static_cast<int>(kMaxPoints)) {
      ack.set_ok(false);
      ack.set_accepted(0);
      ack.set_reject_reason("订阅点数超上限 " + std::to_string(kMaxPoints));
    } else {
      ack.set_ok(true);
      ack.set_accepted(static_cast<uint32_t>(req.point_ids_size()));
    }
    ilrm::rt::Frame frame;
    frame.set_kind(ilrm::rt::Frame::SUBACK);
    frame.set_ts_ns(now_ns());
    frame.set_payload(ack.SerializeAsString());
    const std::string bin = frame.SerializeAsString();
    ws->send(bin.data(), bin.size(), WebSocketMessageType::Binary);
  }

  void handleConnectionClosed(const WebSocketConnectionPtr& ws) override {
    {
      std::lock_guard<std::mutex> lk(g_ws_mu);
      g_ws_clients.erase(ws);
    }
    {
      std::lock_guard<std::mutex> lk(g_session_mu);
      g_sessions.erase(ws);
    }
  }

  WS_PATH_LIST_BEGIN
  WS_PATH_ADD("/ws");
  WS_PATH_LIST_END
};

} // namespace

int main() {
  // 启动 MQTT 订阅线程（生产后端数据源）
  std::thread mqtt(mqtt_thread_fn);
  mqtt.detach();
  // 启动广播发送线程（消费广播队列，独立于 MQTT/event loop）
  std::thread bcast(bcast_thread_fn);
  bcast.detach();

  // 加载 OIDC JWKS（Keycloak 公钥，用于 JWT 签名验证，FR-SEC-02）
  {
    std::ifstream f("D:/RW/ilrm/config/certs/jwks.json");
    if (f) {
      std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      g_jwt_ready = g_jwt.load_jwks(json);
      std::fprintf(stderr, "[gw] JWKS 加载 %s\n", g_jwt_ready ? "成功" : "失败");
    } else {
      std::fprintf(stderr, "[gw] JWKS 文件缺失（config/certs/jwks.json）\n");
    }
  }

  // 加载画面配置（报警阈值/优先级，只读）
  {
    std::ifstream f("D:/RW/ilrm/config/alarm_config.json");
    if (f) {
      g_alarm_config = std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      std::fprintf(stderr, "[gw] 报警配置已加载\n");
    }
  }

  // 加载当前生效发布包版本（release/current.json；FR-ENG-05 运行系统加载发布包）
  {
    std::ifstream f("D:/RW/ilrm/release/current.json");
    if (f) {
      std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      Json::CharReaderBuilder rb;
      Json::Value root;
      std::string errs;
      std::istringstream js(json);
      if (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("version"))
        g_config_version = root["version"].asString();
      std::fprintf(stderr, "[gw] 发布包版本 %s\n", g_config_version.c_str());
    }
  }

  // 加载维护模式状态（FR-OPS-08 持久化，重启不丢）
  {
    std::ifstream f("D:/RW/ilrm/release/maintenance.json");
    if (f) {
      std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      Json::CharReaderBuilder rb;
      Json::Value root;
      std::string errs;
      std::istringstream js(json);
      if (Json::parseFromStream(rb, js, &root, &errs) && root.isMember("enabled"))
        g_maintenance = root["enabled"].asBool();
      std::fprintf(stderr, "[gw] 维护模式 %s\n", g_maintenance ? "开启" : "关闭");
    }
  }

  // 连接 PostgreSQL（meta 模块落库）
  std::fprintf(stderr, "[gw] PostgreSQL 连接 %s\n", pg_connect() ? "成功" : "失败（审计仅内存）");

  // 初始化 OpenTelemetry OTLP 指标导出（FR-OBS-02）
  init_otlp();

  // 托管前端静态文件（生产由网关直接服务；未匹配控制器的请求回落静态文件）
  // 注：完整 mTLS（客户端证书验证）经 SSL_CONF_cmd（VerifyMode=Request + ClientCAFile）
  // 实测未在 Drogon 生效（无证书仍返回 200）；生产建议由反向代理(nginx)做 mTLS 终结。
  // 此处保留服务端 TLS（HTTPS）。
  app().setDocumentRoot("D:/RW/ilrm/frontend/dist")
      .setStaticFilesCacheTime(0)
      .setSSLFiles("D:/RW/ilrm/config/certs/server.crt", "D:/RW/ilrm/config/certs/server.key")
      .addListener("0.0.0.0", 8080)          // HTTP（浏览器用）
      .addListener("0.0.0.0", 8443, true)    // HTTPS（服务端 TLS）
      .setThreadNum(4)
      .run();
  g_stop = true;
  return 0;
}
