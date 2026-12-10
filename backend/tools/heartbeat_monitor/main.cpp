// 心跳监控（采集器主备冗余集成）：订阅主采集器 NDATA 作为心跳，用 failover 逻辑判定主失联与角色切换。
// 演示：ilrm-heartbeat-monitor 作为备份节点，监控主采集器（ilrm-collector-1）的数据流。
#include <MQTTClient.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>

#include "ilrm/redundancy/failover.hpp"

using namespace ilrm::redundancy;

namespace {
volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}
} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  MQTTClient client;
  int rc = MQTTClient_create(&client, "tcp://127.0.0.1:1883", "ilrm-hb-monitor",
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[hb-monitor] MQTT create 失败 rc=%d\n", rc); return 1; }
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer; // 订阅用 3.1.1（EMQX 跨版本）
  conn.keepAliveInterval = 20;
  rc = MQTTClient_connect(client, &conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[hb-monitor] MQTT connect 失败 rc=%d\n", rc); return 2; }
  const std::string topic = "spBv1.0/ilrm/NDATA/ilrm-collector-1";
  MQTTClient_subscribe(client, topic.c_str(), 0);

  uint64_t last_hb = now_ns();
  Role role = Role::Backup;
  const uint64_t kTimeoutNs = 3'000'000'000ULL; // 3s 心跳超时

  std::fprintf(stderr, "[hb-monitor] 监控主采集器 %s（心跳超时 3s）\n", topic.c_str());

  while (!g_stop) {
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* msg = nullptr;
    rc = MQTTClient_receive(client, &t, &tlen, &msg, 1000); // 1s 轮询
    if (rc == MQTTCLIENT_SUCCESS && msg) {
      last_hb = now_ns();
      MQTTClient_freeMessage(&msg);
      MQTTClient_free(t);
    }
    const bool stale = heartbeat_stale(last_hb, now_ns(), kTimeoutNs);
    role = failover(role, stale);
    std::fprintf(stderr, "[hb-monitor] 主采集器 %s → 本节点角色=%s\n",
        stale ? "失联" : "存活", role == Role::Primary ? "主" : "备");
  }

  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  return 0;
}
