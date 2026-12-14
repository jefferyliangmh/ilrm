// ilrm_node：B2 合并单进程数据面（采集 → 有界队列 → 报警 / 历史），节点内不回环公网 MQTT。
// 线程模型（多线程，非单线程）：
//   采集线程：模拟器/协议 → 归一化（死区+缺源时间）→ 更新快照 → push 到报警队列 + 历史队列
//   报警线程：报警队列 pop → 越限检测 → ISA-18.2 状态机 → 报警事件（PG）
//   历史线程：历史队列 pop → ILP 批量 → QuestDB
// 网关（REST/WS）在后续步骤并入（复用 gateway 逻辑）。
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "ilrm/alarm/limit_detector.hpp"
#include "ilrm/alarm/state_machine.hpp"
#include "ilrm/hist/ilp_writer.hpp"
#include "ilrm/node/sample_queue.hpp"
#include "ilrm/normalize/deadband.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sim/simulator.hpp"

#include <drogon/drogon.h>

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

// 报警线程：报警队列 pop → 越限检测 → 状态机 → 事件打印（PG 落库在后续并入）
void alarm_thread(SampleQueue* q) {
  // 演示规则：点 1 高限 60（后续从 PG alarm_rule 加载）
  std::unordered_map<uint64_t, LimitDetector> dets;
  std::unordered_map<uint64_t, Record> recs;
  {
    LimitDetector::Config c;
    c.kind = LimitKind::High;
    c.setpoint = 60.0;
    c.deadband = 2.0;
    c.on_delay_ns = 0;
    c.off_delay_ns = 0;
    dets[1] = LimitDetector(c);
    recs[1] = Record{};
  }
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

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  SampleQueue::Config qc;
  SampleQueue alarm_q(qc);
  SampleQueue hist_q(qc);

  std::thread acq(acq_thread, &alarm_q, &hist_q);
  std::thread alarm(alarm_thread, &alarm_q);
  std::thread hist(hist_thread, &hist_q);

  std::fprintf(stderr, "[ilrm-node] B2 单进程数据面已启动（采集→队列→报警/历史→网关，多线程）\n");

  // 网关（Drogon 主线程）：节点内 REST 读内存快照，不回环公网 MQTT
  drogon::app().addListener("127.0.0.1", 8080).run();

  acq.join();
  alarm.join();
  hist.join();
  return 0;
}
