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
#include "ilrm/alarm/first_out.hpp"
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

// 报警规则（来自 PG alarm_rule 表，与后台配置 CRUD 统一）
struct AlarmRule {
  uint64_t id = 0;
  uint64_t point_id = 0;
  std::string kind;            // high/highhigh/low/lowlow/discrete/deviation/rate
  double setpoint = 0.0;
  double deadband = 0.0;
  double deviation_limit = 0.0; // 偏差限（deviation 用）
  double rate_limit = 0.0;      // 变化率限（rate 用，单位/秒）
  uint64_t on_delay_ns = 0;
  uint64_t off_delay_ns = 0;
  int priority = 0;
  bool requires_ack = true;
  std::string area;
  int target_state = 0;        // 离散量目标状态
  bool first_out = false;      // FR-ALARM-08 首出可选属性
};

// 运行时状态（每个「点 × 规则」一份）：检测器 + 状态机记录
struct Runtime {
  LimitDetector detector;
  Record record;
  uint64_t occurred_at_ns = 0;  // 进入活动态的源时间（FR-ALARM-07 幂等键）
};

// 离散量运行时（FR-ALARM-01 离散进入某一状态）：跟踪当前是否命中目标状态（bool == target_state）
struct DiscreteRuntime {
  bool active = false;          // 当前是否处于离散报警
  uint64_t occurred_at_ns = 0;  // 进入活动态的源时间（幂等键）
};

PGconn* g_pg = nullptr;

bool pg_connect() {
  // SR-01/17.10 安全默认值：口令从环境变量读
  const char* pass = std::getenv("ILRM_PG_PASSWORD");
  if (!pass) { std::fprintf(stderr, "[alarm-engine] 缺 ILRM_PG_PASSWORD 环境变量\n"); return false; }
  const char* host = std::getenv("ILRM_PG_HOST"); if (!host) host = "47.100.177.44";
  const std::string conn = std::string("host=") + host + " port=5432 dbname=ilrm user=ilrm password=" + pass + " sslmode=require";
  g_pg = PQconnectdb(conn.c_str());
  return g_pg && PQstatus(g_pg) == CONNECTION_OK;
}

// 报警事件日志（append-only）：每次状态迁移 INSERT 一条（含责任区 area 供 SR-03 过滤、first_out 供 FR-ALARM-08）
// 用 PQexecParams 参数化（SR-05/17.4：禁止字符串拼 SQL，防注入）
void pg_insert_event(const AlarmRule& r, uint64_t occurred_at_ns, State s, bool first_out = false) {
  if (!g_pg) return;
  char pid[32], prio[8], occ[32];
  std::snprintf(pid, sizeof pid, "%llu", static_cast<unsigned long long>(r.point_id));
  std::snprintf(prio, sizeof prio, "%d", r.priority);
  std::snprintf(occ, sizeof occ, "%llu", static_cast<unsigned long long>(occurred_at_ns));
  const char* state_str = to_string(s);
  const char* area = r.area.empty() ? nullptr : r.area.c_str();
  const char* fo = first_out ? "t" : "f";
  const char* paramValues[7] = { pid, r.kind.c_str(), prio, occ, state_str, area, fo };
  const int paramLengths[7] = {0,0,0,0,0,0,0};
  const int paramFormats[7] = {0,0,0,0,0,0,0};
  PGresult* res = PQexecParams(g_pg,
      "INSERT INTO alarm_event(point_id, kind, priority, occurred_at_ns, state, area, first_out) "
      "VALUES ($1,$2,$3,$4,$5,$6,$7)",
      7, nullptr, paramValues, paramLengths, paramFormats, 0);
  if (res) PQclear(res);
}

// 从 PG alarm_rule 表加载报警规则（替代 alarm_config.json，统一后台配置 CRUD；FR-CFG 报警域）
std::vector<AlarmRule> load_rules_from_pg() {
  std::vector<AlarmRule> rules;
  if (!g_pg) return rules;
  PGresult* res = PQexec(g_pg,
      "SELECT id, point_id, kind, setpoint, deadband, on_delay_ms, off_delay_ms, "
      "priority, requires_ack, area, target_state, deviation_limit, rate_limit "
      "FROM alarm_rule WHERE status='active' ORDER BY id");
  if (!res || PQresultStatus(res) != PGRES_TUPLES_OK) { if (res) PQclear(res); return rules; }
  const int n = PQntuples(res);
  for (int i = 0; i < n; i++) {
    AlarmRule r;
    r.id = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 0)));
    r.point_id = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 1)));
    r.kind = PQgetvalue(res, i, 2);
    r.setpoint = PQgetisnull(res, i, 3) ? 0.0 : std::atof(PQgetvalue(res, i, 3));
    r.deadband = PQgetisnull(res, i, 4) ? 0.0 : std::atof(PQgetvalue(res, i, 4));
    r.on_delay_ns = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 5))) * 1'000'000ULL;
    r.off_delay_ns = static_cast<uint64_t>(std::atoll(PQgetvalue(res, i, 6))) * 1'000'000ULL;
    r.priority = std::atoi(PQgetvalue(res, i, 7));
    r.deviation_limit = PQgetisnull(res, i, 11) ? 0.0 : std::atof(PQgetvalue(res, i, 11));
    r.rate_limit = PQgetisnull(res, i, 12) ? 0.0 : std::atof(PQgetvalue(res, i, 12));
    r.requires_ack = (std::strcmp(PQgetvalue(res, i, 8), "t") == 0);
    r.area = PQgetisnull(res, i, 9) ? "" : PQgetvalue(res, i, 9);
    r.target_state = PQgetisnull(res, i, 10) ? 0 : std::atoi(PQgetvalue(res, i, 10));
    rules.push_back(std::move(r));
  }
  PQclear(res);
  return rules;
}

} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  // 1. PostgreSQL 连接（报警规则从 alarm_rule 表读，与后台配置 CRUD 统一）
  if (!pg_connect()) std::fprintf(stderr, "[alarm-engine] PostgreSQL 连接失败（无规则，不运行）\n");
  const std::vector<AlarmRule> rules = load_rules_from_pg();
  std::fprintf(stderr, "[alarm-engine] 加载 %zu 条报警规则（PG alarm_rule）\n", rules.size());
  if (rules.empty()) return 1;

  // 2. 初始化运行时：模拟量（LimitDetector + Record）+ 离散量（DiscreteRuntime）
  std::unordered_map<std::string, Runtime> rt;        // 模拟量：键 = point_id:kind
  std::unordered_map<uint64_t, DiscreteRuntime> drt;  // 离散量：键 = point_id
  for (const auto& r : rules) {
    if (r.kind == "discrete") { drt[r.point_id] = DiscreteRuntime{}; continue; }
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
    rt[std::to_string(r.point_id) + ":" + r.kind].detector = LimitDetector(c);
  }

  // 首出追踪（FR-ALARM-08）：时间窗口内最早进入活跃态的报警标记为「首出」（根因）
  FirstOutTracker fot;
  constexpr uint64_t kFirstOutWindowNs = 60ULL * 1'000'000'000ULL;  // 60s 首出窗口

  // 3. MQTT 订阅
  MQTTClient client;
  if (MQTTClient_create(&client, "ssl://47.100.177.44:8883", "ilrm-alarm-engine",
                        MQTTCLIENT_PERSISTENCE_NONE, nullptr) != MQTTCLIENT_SUCCESS) return 2;
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer;
  conn.cleansession = 1;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 0;
  ssl.trustStore = nullptr;
  ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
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
      // 先收集质量（name+"/quality" → point_id → quality 0/1/2）
      std::unordered_map<uint64_t, uint8_t> qmap;
      for (const auto& m : p.metrics) {
        const std::string& nm = m.name;
        if (nm.size() > 8 && nm.compare(nm.size() - 8, 8, "/quality") == 0) {
          const uint64_t qpid = sim::point_id_of(nm.substr(0, nm.size() - 8));
          if (qpid) qmap[qpid] = static_cast<uint8_t>(m.int_value);
        }
      }
      for (const auto& m : p.metrics) {
        const std::string& nm = m.name;
        if (nm.size() > 8 && nm.compare(nm.size() - 8, 8, "/quality") == 0) continue;
        const uint64_t pid = sim::point_id_of(nm);
        if (pid == 0) continue;
        // FR-ALARM-01 质量变坏不进过程越限：Bad 样本跳过限值检测（质量变坏由独立质量报警处理）
        const auto qit = qmap.find(pid);
        if (qit != qmap.end() && qit->second == 0) continue;

        // 离散量检测（FR-ALARM-01 离散进入某一状态）：bool == target_state 触发/恢复
        if (m.kind == Metric::Kind::Bool) {
          auto dit = drt.find(pid);
          if (dit == drt.end()) continue;
          // 查该点的离散规则（target_state）
          const AlarmRule* dr = nullptr;
          for (const auto& r : rules) { if (r.point_id == pid && r.kind == "discrete") { dr = &r; break; } }
          if (!dr) continue;
          const bool hit = (m.boolean_value == (dr->target_state != 0));
          DiscreteRuntime& d = dit->second;
          if (hit && !d.active) {          // 进入离散报警
            d.active = true;
            d.occurred_at_ns = ts_ns;
            pg_insert_event(*dr, d.occurred_at_ns, State::Unack);
            std::fprintf(stderr, "[alarm-engine] 点 %llu discrete -> UNACK\n", static_cast<unsigned long long>(pid));
          } else if (!hit && d.active) {   // 退出离散报警（恢复未确认）
            d.active = false;
            pg_insert_event(*dr, d.occurred_at_ns, State::RtnUnack);
            std::fprintf(stderr, "[alarm-engine] 点 %llu discrete -> RTNUN\n", static_cast<unsigned long long>(pid));
          }
          continue;
        }

        // 只处理模拟量（Double）；偏差/变化率/质量检测后续扩展（FR-ALARM-01 完整检测类型）
        if (m.kind != Metric::Kind::Double) continue;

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
          // 进入活跃态时记录源时间作为幂等键（FR-ALARM-07：point_id+kind+occurred_at_ns）+ 首出标记（FR-ALARM-08）
          if (run.record.state == State::Unack) {
            run.occurred_at_ns = ts_ns;
            // 首出：record 之前判断窗口内是否已有更早报警，无则本报警为首出（根因）
            const bool is_first = (fot.first_out(ts_ns, kFirstOutWindowNs) == 0);
            fot.record(r.id, ts_ns);
            pg_insert_event(r, run.occurred_at_ns, run.record.state, is_first);
          } else {
            pg_insert_event(r, run.occurred_at_ns, run.record.state);
          }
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
