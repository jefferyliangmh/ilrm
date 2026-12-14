// Modbus TCP 客户端适配器（acq_modbus）：连接 Modbus 服务器，读取保持寄存器/线圈并作为独立边缘节点发布 Sparkplug NDATA。
// 对应 FR-ACQ-02 / 阶段 3：modbus-demo-server → acq_modbus → EMQX → hist-writer/gateway。
// 点映射：保持寄存器 0..3 → 点 2001..2004（模拟量，×10 还原）；线圈 0..3 → 点 2101..2104（数字量）。
#include <modbus.h>
#include <MQTTClient.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <thread>

#include "ilrm/common/sample.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

using namespace ilrm;
using namespace ilrm::sparkplug;

namespace {

volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

constexpr const char* kEdgeId = "ilrm-modbus-1";

std::string topic(const char* kind) {
  return std::string("spBv1.0/ilrm/") + kind + "/" + kEdgeId;
}

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}
uint64_t now_ms() { return now_ns() / 1'000'000ULL; }

bool publish(MQTTClient client, const std::string& tp, const std::string& payload) {
  MQTTProperties props = MQTTProperties_initializer;
  MQTTClient_deliveryToken dt;
  MQTTResponse resp = MQTTClient_publish5(client, tp.c_str(), static_cast<int>(payload.size()),
                                          payload.data(), 0, 0, &props, &dt);
  return resp.reasonCode == MQTTREASONCODE_SUCCESS;
}

} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  // ---- 1. 连接 Modbus TCP 服务器 ----
  modbus_t* mb = modbus_new_tcp("127.0.0.1", 5020);
  if (!mb) { std::fprintf(stderr, "[acq-modbus] modbus_new_tcp 失败\n"); return 1; }
  modbus_set_slave(mb, 1);
  if (modbus_connect(mb) != 0) { std::fprintf(stderr, "[acq-modbus] 连接 Modbus 服务器失败\n"); modbus_free(mb); return 2; }
  std::fprintf(stderr, "[acq-modbus] 已连接 Modbus 服务器 127.0.0.1:5020\n");

  // ---- 2. 连接 EMQX（MQTT 5）----
  MQTTClient client;
  int rc = MQTTClient_create(&client, "ssl://47.100.177.44:8883", kEdgeId,
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[acq-modbus] MQTT create 失败 rc=%d\n", rc); modbus_free(mb); return 3; }
  const std::string death_topic = topic("NDEATH");
  MQTTClient_willOptions will = MQTTClient_willOptions_initializer;
  will.topicName = death_topic.c_str();
  will.qos = 0;
  will.retained = 0;
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer5;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 1;
  ssl.trustStore = "D:/RW/ilrm/config/certs/ca.crt";
  ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
  conn.ssl = &ssl;
  conn.will = &will;
  rc = MQTTClient_connect(client, &conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[acq-modbus] MQTT connect 失败 rc=%d\n", rc); modbus_free(mb); return 4; }

  // ---- 3. NBIRTH（4 模拟量 + 4 数字量）----
  {
    Payload birth;
    birth.seq = 0;
    birth.timestamp = now_ms();
    for (uint64_t pid = 2001; pid <= 2004; pid++) {
      Metric m;
      m.name = sim::point_name(pid);
      m.datatype = DataType::Double;
      birth.metrics.push_back(std::move(m));
    }
    for (uint64_t pid = 2101; pid <= 2104; pid++) {
      Metric m;
      m.name = sim::point_name(pid);
      m.datatype = DataType::Boolean;
      birth.metrics.push_back(std::move(m));
    }
    if (!publish(client, topic("NBIRTH"), birth.encode()))
      std::fprintf(stderr, "[acq-modbus] NBIRTH 发布失败\n");
  }

  std::fprintf(stderr, "[acq-modbus] 发布到 %s\n", topic("NDATA").c_str());

  // ---- 4. 主循环：读寄存器/线圈 → NDATA ----
  uint64_t seq = 0;
  while (!g_stop) {
    uint16_t regs[4] = {0, 0, 0, 0};
    uint8_t bits[4] = {0, 0, 0, 0};
    const int nr = modbus_read_registers(mb, 0, 4, regs);
    const int nb = modbus_read_bits(mb, 0, 4, bits);

    Payload data;
    data.seq = ++seq;
    data.timestamp = now_ms();
    if (nr == 4) {
      for (uint64_t pid = 2001; pid <= 2004; pid++) {
        const double v = static_cast<double>(regs[pid - 2001]) / 10.0; // ×10 还原
        data.metrics.push_back(Metric::make_double(sim::point_name(pid), v));
      }
    }
    if (nb == 4) {
      for (uint64_t pid = 2101; pid <= 2104; pid++) {
        data.metrics.push_back(Metric::make_bool(sim::point_name(pid), bits[pid - 2101] != 0));
      }
    }
    if (!data.metrics.empty()) publish(client, topic("NDATA"), data.encode());
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }

  // ---- 5. NDEATH + 收尾 ----
  Payload death;
  death.seq = ++seq;
  publish(client, topic("NDEATH"), death.encode());
  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  modbus_close(mb);
  modbus_free(mb);
  return 0;
}
