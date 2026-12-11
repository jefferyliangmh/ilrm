// 报警引擎（FR-ALARM 运行时流水线）：订阅 EMQX NDATA → 越限检测 → ISA-18.2 状态机 → 报警事件落 PostgreSQL。
// 数据流：uns-edge(Sparkplug) → EMQX → alarm-engine（检测+状态机）→ PostgreSQL alarm_event（事件日志，append-only）。
// 纯逻辑（limit_detector + state_machine）复用，时间由样本源时间注入（SRS 17.2）。离散量检测后续扩展。
#include <MQTTClient.h>
#include <json/json.h>
#include <libpq-fe.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "ilrm/alarm/limit_detector.hpp"
#include "ilrm/alarm/state_machine.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

using namespace ilrm;
using namespace ilrm::alarm;
using namespace ilrm::sparkplug;

namespace {

std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

// 报警规则（来自 alarm_config.json）
struct AlarmRule {
  uint64_t point_id = 0;
  std::string kind;            // high/highhigh/low/lowlow/discrete
  double setpoint = 0.0;
  double deadband = 0.0;
  uint64_t on_delay_ns = 0;
  uint64_t off_delay_ns = 0;
  int priority = 0;
  bool requires_ack = true;
  std::string area;
  int target_state = 0;        // 离散量目标状态
};

// 运行时状态（每个「点 × 规则」一份）：检测器 + 状态机记录
struct Runtime {
  LimitDetector detector;
  Record record;
  uint64_t occurred_at_ns = 0;  // 进入活动态的源时间（FR-ALARM-07 幂等键）
};

PGconn* g_pg = nullptr;

bool pg_connect() {
  g_pg = PQconnectdb("host=127.0.0.1 port=5432 dbname=ilrm user=ilrm password=ilrm_dev_password sslmode=require");
  return g_pg && PQstatus(g_pg) == CONNECTION_OK;
}

// 报警事件日志（append-only）：每次状态迁移 INSERT 一条
void pg_insert_event(const AlarmRule& r, uint64_t occurred_at_ns, State s) {
  if (!g_pg) return;
  char sql[512];
  std::snprintf(sql, sizeof sql,
      "INSERT INTO alarm_event(point_id, kind, priority, occurred_at_ns, state) "
      "VALUES (%llu, '%s', %d, %llu, '%s')",
      static_cast<unsigned long long>(r.point_id), r.kind.c_str(), r.priority,
      static_cast<unsigned long long>(occurred_at_ns), to_string(s));
  PGresult* res = PQexec(g_pg, sql);
  if (res) PQclear(res);
}

// 加载报警配置
std::vector<AlarmRule> load_rules(const char* path) {
  std::vector<AlarmRule> rules;
  std::ifstream f(path);
  if (!f) { std::fprintf(stderr, "[alarm-engine] 报警配置缺失 %s\n", path); return rules; }
  std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  Json::CharReaderBuilder rb;
  Json::Value root;
  std::string errs;
  std::istringstream js(json);
  if (!Json::parseFromStream(rb, js, &root, &errs)) return rules;
  for (const auto& a : root["alarms"]) {
    AlarmRule r;
    r.point_id = a["point_id"].asUInt64();
    r.kind = a["kind"].asString();
    r.setpoint = a.get("setpoint", 0.0).asDouble();
    r.deadband = a.get("deadband", 0.0).asDouble();
    r.on_delay_ns = static_cast<uint64_t>(a.get("on_delay_ms", 0).asInt64()) * 1'000'000ULL;
    r.off_delay_ns = static_cast<uint64_t>(a.get("off_delay_ms", 0).asInt64()) * 1'000'000ULL;
    r.priority = a.get("priority", 0).asInt();
    r.requires_ack = a.get("requires_ack", true).asBool();
    r.area = a.get("area", "").asString();
    r.target_state = a.get("target_state", 0).asInt();
    rules.push_back(std::move(r));
  }
  return rules;
}

} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  // 1. 报警配置 + PostgreSQL
  const std::vector<AlarmRule> rules = load_rules("D:/RW/ilrm/config/alarm_config.json");
  std::fprintf(stderr, "[alarm-engine] 加载 %zu 条报警规则\n", rules.size());
  if (rules.empty()) return 1;
  if (!pg_connect()) std::fprintf(stderr, "[alarm-engine] PostgreSQL 连接失败（事件不入库）\n");

  // 2. 每个模拟量规则初始化运行时（LimitDetector + Record）
  std::unordered_map<std::string, Runtime> rt;  // 键 = point_id:kind
  for (const auto& r : rules) {
    if (r.kind == "discrete") continue;  // 离散量检测后续扩展
    LimitDetector::Config c;
    c.kind = (r.kind == "high") ? LimitKind::High :
             (r.kind == "highhigh") ? LimitKind::HighHigh :
             (r.kind == "low") ? LimitKind::Low : LimitKind::LowLow;
    c.setpoint = r.setpoint;
    c.deadband = r.deadband;
    c.on_delay_ns = r.on_delay_ns;
    c.off_delay_ns = r.off_delay_ns;
    rt[std::to_string(r.point_id) + ":" + r.kind].detector = LimitDetector(c);
  }

  // 3. MQTT 订阅
  MQTTClient client;
  if (MQTTClient_create(&client, "ssl://127.0.0.1:8883", "ilrm-alarm-engine",
                        MQTTCLIENT_PERSISTENCE_NONE, nullptr) != MQTTCLIENT_SUCCESS) return 2;
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer;
  conn.cleansession = 1;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 0;
  ssl.trustStore = nullptr;
  conn.ssl = &ssl;
  if (MQTTClient_connect(client, &conn) != MQTTCLIENT_SUCCESS) return 3;
  const std::string topic = "spBv1.0/ilrm/NDATA/+";
  if (MQTTClient_subscribe(client, topic.c_str(), 0) != MQTTCLIENT_SUCCESS) return 4;
  std::fprintf(stderr, "[alarm-engine] 订阅 %s，运行中\n", topic.c_str());

  // 4. 检测循环：接收 Sparkplug NDATA → 对每个模拟量样本跑越限检测 → 状态机迁移 → 报警事件落 PG
  while (!g_stop) {
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* msg = nullptr;
    if (MQTTClient_receive(client, &t, &tlen, &msg, 5000) != MQTTCLIENT_SUCCESS || !msg) continue;

    Payload p;
    if (decode_payload(std::string(static_cast<const char*>(msg->payload), msg->payloadlen), p)) {
      // 样本源时间（纳秒）：优先用 Sparkplug 消息时间戳，缺省回退到当前时间（FR-TIME-02 源时间语义）
      const uint64_t ts_ns = (p.timestamp ? p.timestamp : now_ns() / 1'000'000ULL) * 1'000'000ULL;
      for (const auto& m : p.metrics) {
        const uint64_t pid = sim::point_id_of(m.name);
        // 只处理模拟量；离散量/偏差/变化率/质量检测后续扩展（FR-ALARM-01 完整检测类型）
        if (pid == 0 || m.kind != Metric::Kind::Double) continue;

        // 遍历该点的所有报警规则（high/highhigh/low/lowlow），每条规则独立检测 + 独立状态机
        for (const auto& r : rules) {
          if (r.point_id != pid || r.kind == "discrete") continue;
          Runtime& run = rt[std::to_string(pid) + ":" + r.kind];
          // 越限检测器（开/关延时 + 死区回差）：返回 Activate/ReturnNormal 事件，无事件则空
          const std::optional<Event> ev = run.detector.update(m.double_value, ts_ns);
          if (!ev) continue;
          const bool active = run.detector.active();
          const Record old = run.record;
          // ISA-18.2 状态机迁移（纯逻辑 step），时间由样本源时间注入（SRS 17.2）
          run.record = step(run.record, *ev, active);
          if (run.record.state == old.state) continue;
          // 进入活跃态时记录源时间作为幂等键（FR-ALARM-07：point_id+kind+occurred_at_ns）
          if (run.record.state == State::Unack) run.occurred_at_ns = ts_ns;
          pg_insert_event(r, run.occurred_at_ns, run.record.state);
          std::fprintf(stderr, "[alarm-engine] 点 %llu %s -> %s\n",
              static_cast<unsigned long long>(pid), r.kind.c_str(), to_string(run.record.state));
        }
      }
    }
    MQTTClient_freeMessage(&msg);
    MQTTClient_free(t);
  }

  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  if (g_pg) PQfinish(g_pg);
  return 0;
}
