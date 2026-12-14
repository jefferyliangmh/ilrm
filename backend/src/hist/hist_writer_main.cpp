// 历史写入器（阶段 2 完整链路）：订阅 EMQX 的 Sparkplug NDATA → 解码 → ILP 批量写 QuestDB。
// 数据流：uns-edge(模拟器→Sparkplug→EMQX) → hist-writer(EMQX→解码→QuestDB)。
// 生产路径的度量名→点ID 映射由 NBIRTH 别名绑定完成；本文件用静态映射作为演示。
#include <MQTTClient.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>

#include "ilrm/hist/ilp_writer.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"
#include "ilrm/spool/spool.hpp"

using namespace ilrm;
using namespace ilrm::hist;
using namespace ilrm::sparkplug;

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

// 度量名 → 点 ID（p<id> 解析；生产由 NBIRTH 的 alias 绑定）
uint64_t point_id_of(const std::string& name) {
  return ilrm::sim::point_id_of(name);
}
} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  // 1) QuestDB ILP 写入器（主库 9009）
  IlpWriter::Config wcfg;
  wcfg.host = "47.100.177.44";
  wcfg.port = 9009;
  IlpWriter writer(wcfg);
  if (!writer.connect()) {
    // 存储转发：QuestDB 暂不可达不退出，转 spool 落盘，恢复后自动补传（FR-FLOW-04）
    std::fprintf(stderr, "[hist-writer] QuestDB 暂不可达，转 spool 落盘，恢复后自动补传\n");
  }

  // 1b) QuestDB 备库双写（自研同步：同一 MQTT 流同时写主备，替代开源版缺失的内置复制）
  IlpWriter::Config scfg;
  scfg.host = "47.100.177.44";
  scfg.port = 9011;
  IlpWriter writer_standby(scfg);
  if (!writer_standby.connect()) {
    std::fprintf(stderr, "[hist-writer] QuestDB 备库暂不可达（仅写主库）\n");
  }

  // 2) MQTT 订阅（同步客户端 MQTT 3.1.1，EMQX 跨版本路由）
  MQTTClient client;
  int rc = MQTTClient_create(&client, "ssl://47.100.177.44:8883", "ilrm-hist-writer",
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "MQTT create 失败 rc=%d\n", rc); return 3; }
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer;
  conn.cleansession = 1;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 1;
  ssl.trustStore = "D:/RW/ilrm/config/certs/ca.crt";
  ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
  conn.ssl = &ssl;
  rc = MQTTClient_connect(client, &conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "MQTT connect 失败 rc=%d\n", rc); return 4; }

  const std::string topic = "spBv1.0/ilrm/NDATA/+"; // 通配：所有边缘节点（uns-edge / acq-opcua 等）
  rc = MQTTClient_subscribe(client, topic.c_str(), 0);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "MQTT subscribe 失败 rc=%d\n", rc); return 5; }
  std::fprintf(stderr, "[hist-writer] 订阅 %s → QuestDB %s:%u\n", topic.c_str(), wcfg.host.c_str(), wcfg.port);

  // 每点单调序列号（补传去重键）
  std::unordered_map<uint64_t, uint64_t> seq_of;

  // 存储转发 spool（FR-FLOW-04：QuestDB 不可达时落盘，恢复后幂等补传）
  ilrm::spool::Spool spool_q({64 * 1024 * 1024});

  // 3) 接收循环：解码 Sparkplug → Sample → ILP（QuestDB 断时转 spool）
  while (!g_stop) {
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* msg = nullptr;
    rc = MQTTClient_receive(client, &t, &tlen, &msg, 5000);
    if (rc != MQTTCLIENT_SUCCESS || !msg) continue;

    Payload p;
    if (decode_payload(std::string(static_cast<const char*>(msg->payload), msg->payloadlen), p)) {
      // 尝试重连（QuestDB 断线后恢复；connect 幂等）
      if (!writer.is_open()) writer.connect();
      if (!writer_standby.is_open()) writer_standby.connect();

      // 先补传积压（若 QuestDB 已恢复）
      if (writer.is_open() && spool_q.size() > 0) {
        const size_t replayed = spool_q.drain([&](const Sample& ss) {
          writer.write(ss);
          return true;
        });
        writer.flush();
        if (replayed > 0)
          std::fprintf(stderr, "[hist-writer] 补传 %zu 条\n", replayed);
      }

      const uint64_t ingress = now_ns();
      // 先收集质量 metric（name+"/quality" → point_id → quality）
      std::unordered_map<uint64_t, uint8_t> qmap;
      for (const auto& m : p.metrics) {
        const std::string& nm = m.name;
        if (nm.size() > 8 && nm.compare(nm.size() - 8, 8, "/quality") == 0) {
          const uint64_t qpid = point_id_of(nm.substr(0, nm.size() - 8));
          if (qpid) qmap[qpid] = static_cast<uint8_t>(m.int_value);
        }
      }
      for (const auto& m : p.metrics) {
        const std::string& nm = m.name;
        if (nm.size() > 8 && nm.compare(nm.size() - 8, 8, "/quality") == 0) continue;
        const uint64_t pid = point_id_of(nm);
        if (pid == 0) continue;

        Sample s;
        s.point_id = pid;
        s.ingress_ts_ns = ingress;
        s.source_ts_ns = (m.timestamp ? m.timestamp : p.timestamp) * 1'000'000ULL; // ms → ns
        const auto qit = qmap.find(pid);
        s.quality = (qit != qmap.end()) ? qit->second : static_cast<uint8_t>(Quality::Good);
        s.time_valid = 1;
        s.sequence = (m.alias ? m.alias : ++seq_of[pid]);  // 序列号用 metric alias（补传去重键）
        switch (m.kind) {
          case Metric::Kind::Double:
            s.value_type = static_cast<uint8_t>(ValueType::Double);
            s.value_double = m.double_value;
            break;
          case Metric::Kind::Bool:
            s.value_type = static_cast<uint8_t>(ValueType::Bool);
            s.value_bool = m.boolean_value ? 1 : 0;
            break;
          case Metric::Kind::Int64:
            s.value_type = static_cast<uint8_t>(ValueType::Int64);
            s.value_int = m.int_value;
            break;
          default:
            continue;
        }
        if (writer.is_open()) {
          writer.write(s);
        } else {
          (void)spool_q.append(s); // QuestDB 不可达 → 落 spool
        }
        if (writer_standby.is_open()) writer_standby.write(s); // 备库双写
      }
      writer.flush();
      writer_standby.flush();
    }
    MQTTClient_freeMessage(&msg);
    MQTTClient_free(t);
  }

  writer.flush();
  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  std::fprintf(stderr, "[hist-writer] 已写入 %llu 行，丢弃 %llu 行\n",
               static_cast<unsigned long long>(writer.written()),
               static_cast<unsigned long long>(writer.dropped()));
  return 0;
}
