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

  std::fprintf(stderr, "[ilrm-node] B2 单进程数据面已启动（采集→队列→报警/历史，多线程）\n");

  acq.join();
  alarm.join();
  hist.join();
  return 0;
}
