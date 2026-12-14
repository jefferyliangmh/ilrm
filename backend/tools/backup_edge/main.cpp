// 备份采集器（FR-HA-01）：监控主采集器（ilrm-collector-1）NDATA 作为心跳，
// 主失联 3s 内晋升为主并接管发布（NBIRTH + NDATA），主恢复后退位停止发布。
// 用独立 Edge Node ID（ilrm-collector-1-backup），满足 FR-HA-04「不允许两个活动侧同时向同一 Edge Node ID 发布」。
// 双连接：订阅 client（MQTT 3.1.1，收主心跳）+ 发布 client（MQTT 5，接管后发 Sparkplug 报文）。
#include <MQTTClient.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

#include "ilrm/redundancy/failover.hpp"
#include "ilrm/sim/simulator.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

using namespace ilrm;
using namespace ilrm::redundancy;
using namespace ilrm::sim;
using namespace ilrm::sparkplug;

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

const char* kGroup = "ilrm";
const char* kPrimaryEdge = "ilrm-collector-1";        // 主采集器（心跳源）
const char* kBackupEdge = "ilrm-collector-1-backup";  // 备份采集器（接管后发布身份）

std::string topic(const char* edge, const char* msg) {
  return std::string("spBv1.0/") + kGroup + "/" + msg + "/" + edge;
}

uint64_t now_ms() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}
uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

// 发布一条 Sparkplug 报文（MQTT 5 publish5）
void publish_payload(MQTTClient pub, const std::string& topic_name, const std::string& payload) {
  MQTTClient_deliveryToken dt;
  MQTTProperties props = MQTTProperties_initializer;
  MQTTResponse resp = MQTTClient_publish5(pub, topic_name.c_str(),
      static_cast<int>(payload.size()), payload.data(), 0, 0, &props, &dt);
  if (resp.reasonCode != MQTTREASONCODE_SUCCESS)
    std::fprintf(stderr, "[backup-edge] 发布失败 topic=%s rc=%d\n", topic_name.c_str(), static_cast<int>(resp.reasonCode));
}
} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif
  setvbuf(stderr, nullptr, _IONBF, 0);

  // 模拟器（与主相同的 300 点，接管后产生同构样本流）
  SimConfig sc;
  sc.interval_ns = 1'000'000'000ULL; // 1s
  sc.base_time_ns = now_ns();
  sc.points = make_demo_points(300);
  Simulator sim(sc);

  // ---- 订阅 client（MQTT 3.1.1）：收主采集器 NDATA 作为心跳 ----
  MQTTClient sub_client;
  int rc = MQTTClient_create(&sub_client, "ssl://47.100.177.44:8883", "ilrm-backup-sub",
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "订阅 MQTT create 失败 rc=%d\n", rc); return 1; }
  MQTTClient_connectOptions sub_conn = MQTTClient_connectOptions_initializer; // 3.1.1（订阅用）
  sub_conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions sub_ssl = MQTTClient_SSLOptions_initializer;
  sub_ssl.enableServerCertAuth = 1;
  sub_ssl.trustStore = "D:/RW/ilrm/config/certs/ca.crt";
  sub_ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  sub_ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
  sub_conn.ssl = &sub_ssl;
  rc = MQTTClient_connect(sub_client, &sub_conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "订阅 MQTT connect 失败 rc=%d\n", rc); return 2; }
  const std::string primary_topic = topic(kPrimaryEdge, "NDATA");
  rc = MQTTClient_subscribe(sub_client, primary_topic.c_str(), 0);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "订阅失败 rc=%d\n", rc); return 3; }

  // ---- 发布 client（MQTT 5）：接管后才创建连接 ----
  MQTTClient pub_client = nullptr;
  bool pub_ready = false;

  uint64_t last_hb = now_ns();
  Role role = Role::Backup;
  bool birth_sent = false;
  uint64_t seq = 0;
  const uint64_t kTimeoutNs = 3'000'000'000ULL; // 3s 心跳超时（< 5s 接管要求）

  std::fprintf(stderr, "[backup-edge] 监控主采集器 %s（心跳超时 3s），本节点=%s\n",
      primary_topic.c_str(), kBackupEdge);

  while (!g_stop) {
    // 收主 NDATA 心跳（非阻塞 1s）
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* msg = nullptr;
    if (MQTTClient_receive(sub_client, &t, &tlen, &msg, 1000) == MQTTCLIENT_SUCCESS && msg) {
      last_hb = now_ns();
      MQTTClient_freeMessage(&msg);
      MQTTClient_free(t);
    }

    // 心跳超时判定 + 角色仲裁（纯逻辑 failover）
    const bool stale = heartbeat_stale(last_hb, now_ns(), kTimeoutNs);
    const Role prev = role;
    role = failover(role, stale);

    if (role == Role::Primary) {
      // 晋升为主：懒创建发布 client（MQTT 5）并接管发布
      if (!pub_ready) {
        rc = MQTTClient_create(&pub_client, "ssl://47.100.177.44:8883", kBackupEdge,
                               MQTTCLIENT_PERSISTENCE_NONE, nullptr);
        MQTTClient_connectOptions pub_conn = MQTTClient_connectOptions_initializer5; // MQTT 5（publish5 匹配）
        pub_conn.keepAliveInterval = 20;
        MQTTClient_SSLOptions pub_ssl = MQTTClient_SSLOptions_initializer;
        pub_ssl.enableServerCertAuth = 1;
        pub_ssl.trustStore = "D:/RW/ilrm/config/certs/ca.crt";
  pub_ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  pub_ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
        pub_conn.ssl = &pub_ssl;
        if (MQTTClient_connect(pub_client, &pub_conn) != MQTTCLIENT_SUCCESS) {
          std::fprintf(stderr, "[backup-edge] 发布 MQTT connect 失败\n");
          std::this_thread::sleep_for(std::chrono::seconds(1));
          continue;
        }
        pub_ready = true;
        std::fprintf(stderr, "[backup-edge] 主失联 → 备份晋升为主，已连接发布通道（接管）\n");
      }

      // 首次发 NBIRTH（节点出生证书）
      if (!birth_sent) {
        Payload birth;
        birth.seq = 0;
        birth.timestamp = now_ms();
        for (const auto& pt : sc.points) {
          Metric m;
          m.name = point_name(pt.point_id);
          m.datatype = (pt.type == ValueType::Bool) ? DataType::Boolean : DataType::Double;
          birth.metrics.push_back(std::move(m));
        }
        publish_payload(pub_client, topic(kBackupEdge, "NBIRTH"), birth.encode());
        birth_sent = true;
        std::fprintf(stderr, "[backup-edge] 已发 NBIRTH（接管发布，Edge=%s）\n", kBackupEdge);
      }

      // 每步发 NDATA（模拟器步进）
      Payload data;
      data.seq = ++seq;
      for (const auto& s : sim.step()) {
        data.timestamp = s.ingress_ts_ns / 1'000'000ULL;
        switch (static_cast<ValueType>(s.value_type)) {
          case ValueType::Double:
            data.metrics.push_back(Metric::make_double(point_name(s.point_id), s.value_double));
            break;
          case ValueType::Bool:
            data.metrics.push_back(Metric::make_bool(point_name(s.point_id), s.value_bool != 0));
            break;
          default: break;
        }
      }
      publish_payload(pub_client, topic(kBackupEdge, "NDATA"), data.encode());
    } else {
      if (prev == Role::Primary) {
        std::fprintf(stderr, "[backup-edge] 主恢复 → 备份退位，停止发布\n");
        if (pub_client) { MQTTClient_disconnect(pub_client, 1000); MQTTClient_destroy(&pub_client); pub_client = nullptr; }
        pub_ready = false;
        birth_sent = false;
      }
    }

    std::this_thread::sleep_for(std::chrono::nanoseconds(sc.interval_ns));
  }

  MQTTClient_disconnect(sub_client, 1000);
  MQTTClient_destroy(&sub_client);
  if (pub_client) { MQTTClient_disconnect(pub_client, 1000); MQTTClient_destroy(&pub_client); }
  return 0;
}
