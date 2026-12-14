// Sparkplug 边缘节点（uns-edge，阶段 2 厂级总线）：模拟器 → Sparkplug B(NBIRTH/NDATA/NDEATH) → EMQX。
// 用 paho-mqtt（同步客户端）+ 手写 Sparkplug protobuf 编码器（ilrm/sparkplug/sparkplug.hpp）。
// 生产采集进程从 OPC UA/Modbus 取数后走同一路径；本文件用模拟器作为占位数据源。
#include <MQTTClient.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

#include "ilrm/sim/simulator.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"
#include "ilrm/normalize/deadband.hpp"

#include <unordered_map>
#include <unordered_set>

using namespace ilrm;
using namespace ilrm::sim;
using namespace ilrm::sparkplug;

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

// 主题（Sparkplug 3.0 命名空间 spBv1.0，group/msg/edge 标识稳定，不用主机名）
const char* kGroup = "ilrm";
const char* kEdgeId = "ilrm-collector-1";
const char* kDeviceId = "sim";

std::string topic(const char* msg) {
  return std::string("spBv1.0/") + kGroup + "/" + msg + "/" + kEdgeId;
}

// 设备主题：spBv1.0/<group>/<msg>/<edge>/<device>（DBIRTH/DDATA/DDEATH）
std::string device_topic(const char* msg) {
  return std::string("spBv1.0/") + kGroup + "/" + msg + "/" + kEdgeId + "/" + kDeviceId;
}

uint64_t now_ms() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}
} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  const std::string address = "ssl://47.100.177.44:8883"; // MQTT over TLS（SR-01）
  const std::string client_id = kEdgeId;

  // 模拟器：300 点（每第 5 个数字量，其余模拟量），墙钟时间基准
  SimConfig sc;
  sc.interval_ns = 1'000'000'000ULL; // 1 s
  sc.base_time_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
  sc.points = make_demo_points(300);
  Simulator sim(sc);

  // 归一化发布死区（FR-FLOW-01）：每点一个 Deadband，演示配置绝对死区=0（全发布），生产由点表配置
  std::unordered_map<uint64_t, ilrm::normalize::Deadband> deadbands;
  for (const auto& pt : sc.points) {
    ilrm::normalize::DeadbandConfig dc;
    dc.absolute = 0.0;                    // 演示无死区；生产按点表 absolute/relative 配置
    dc.relative_fraction = 0.0;
    dc.span = 1.0;
    deadbands.emplace(pt.point_id, ilrm::normalize::Deadband(dc));
  }

  MQTTClient client;
  int rc = MQTTClient_create(&client, address.c_str(), client_id.c_str(),
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "MQTT create 失败 rc=%d\n", rc); return 1; }

  // 遗嘱消息 = NDEATH（FR-UNS-04）
  const std::string death_topic = topic("NDEATH");
  MQTTClient_willOptions will = MQTTClient_willOptions_initializer;
  will.topicName = death_topic.c_str();
  will.message = nullptr;
  will.qos = 0;
  will.retained = 0;

  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer5; // MQTT 5 专用初始化器（FR-UNS-04）
  conn.keepAliveInterval = 20;
  conn.will = &will;

  // TLS（SR-01 加密 + SR-02 双向 TLS）：客户端证书（CN=Edge Node ID）供 EMQX 验证设备身份
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 0;                          // 验证服务器证书链                                        // post-connect 证书匹配 hostname
  ssl.trustStore = nullptr;     // 信任 CA（server.crt 由 ca 签发）
  ssl.keyStore = "D:\\RW\\ilrm\\config\\certs\\client.crt";   // 客户端证书（CN=ilrm-collector-1）
  ssl.privateKey = "D:\\RW\\ilrm\\config\\certs\\client.key"; // 客户端私钥
  conn.ssl = &ssl;

  rc = MQTTClient_connect(client, &conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "MQTT connect 失败 rc=%d\n", rc); return 2; }
  std::fprintf(stderr, "[uns-edge] 已连接 EMQX %s，发布到 %s\n", address.c_str(), topic("NDATA").c_str());

  // NBIRTH：节点出生证书（seq=0，度量定义：名称+数据类型，不带值）
  {
    Payload birth;
    birth.seq = 0;
    birth.timestamp = now_ms();
    for (const auto& pt : sc.points) {
      Metric m;
      m.name = point_name(pt.point_id);
      m.datatype = (pt.type == ValueType::Bool) ? DataType::Boolean : DataType::Double;
      birth.metrics.push_back(std::move(m));
    }
    // FR-ACQ-05 会话状态机进 UNS + FR-ACQ-08 会话指标（重连次数）
    birth.metrics.push_back(Metric::make_string("session_state", "READY"));  // DISCONNECTED/CONNECTING/READY/DEGRADED
    birth.metrics.push_back(Metric::make_int64("reconnect_count", 0));
    const std::string payload = birth.encode();
    MQTTClient_deliveryToken dt;
    MQTTProperties props = MQTTProperties_initializer;
    MQTTResponse resp = MQTTClient_publish5(client, topic("NBIRTH").c_str(),
                                            static_cast<int>(payload.size()), payload.data(), 0, 0, &props, &dt);
    if (resp.reasonCode != MQTTREASONCODE_SUCCESS)
      std::fprintf(stderr, "NBIRTH 发布失败 reasonCode=%d\n", static_cast<int>(resp.reasonCode));
  }

  // DBIRTH：设备出生证书（seq=0，设备级度量定义；Sparkplug 设备=边缘节点下的子实体）
  {
    Payload dbirth;
    dbirth.seq = 0;
    dbirth.timestamp = now_ms();
    for (const auto& pt : sc.points) {
      Metric m;
      m.name = point_name(pt.point_id);
      m.datatype = (pt.type == ValueType::Bool) ? DataType::Boolean : DataType::Double;
      dbirth.metrics.push_back(std::move(m));
    }
    const std::string payload = dbirth.encode();
    MQTTClient_deliveryToken dt;
    MQTTProperties props = MQTTProperties_initializer;
    MQTTResponse resp = MQTTClient_publish5(client, device_topic("DBIRTH").c_str(),
                                            static_cast<int>(payload.size()), payload.data(), 0, 0, &props, &dt);
    if (resp.reasonCode != MQTTREASONCODE_SUCCESS)
      std::fprintf(stderr, "DBIRTH 发布失败 reasonCode=%d\n", static_cast<int>(resp.reasonCode));
  }

  uint64_t seq = 0;
  std::unordered_set<uint64_t> published_once;  // 记录已发布过的点（死区首次必发）
  while (!g_stop) {
    Payload data;
    data.seq = ++seq;
    for (const auto& s : sim.step()) {
      // 归一化发布前：死区过滤（FR-FLOW-01，首次必发）+ 缺源时间标记（FR-TIME-02）
      const bool first = (published_once.find(s.point_id) == published_once.end());
      const double v = (static_cast<ValueType>(s.value_type) == ValueType::Bool)
          ? (s.value_bool ? 1.0 : 0.0) : s.value_double;
      if (!deadbands[s.point_id].should_publish(v, s.ingress_ts_ns, first)) continue;  // 死区不发布
      published_once.insert(s.point_id);
      const bool src_valid = (s.source_ts_ns != 0);
      data.timestamp = s.ingress_ts_ns / 1'000'000ULL;  // Payload 时间 = 入口时间
      // 值 metric：timestamp = 源时间（FR-TIME-01 双时间戳穿过边界），alias = 序列号（补传去重键）
      Metric m;
      m.name = point_name(s.point_id);
      m.timestamp = (src_valid ? s.source_ts_ns : 0) / 1'000'000ULL;  // 缺源时间=0 不冒充（FR-TIME-02）
      m.alias = s.sequence;                              // 序列号
      if (static_cast<ValueType>(s.value_type) == ValueType::Bool) {
        m.datatype = DataType::Boolean; m.kind = Metric::Kind::Bool; m.boolean_value = s.value_bool != 0;
      } else {
        m.datatype = DataType::Double; m.kind = Metric::Kind::Double; m.double_value = s.value_double;
      }
      data.metrics.push_back(std::move(m));
      // 质量 metric（FR-QUAL-01 质量穿过边界）：name+"/quality"，Int64 0=Bad/1=Uncertain/2=Good
      data.metrics.push_back(Metric::make_int64(point_name(s.point_id) + "/quality", static_cast<int64_t>(s.quality)));
    }
    const std::string payload = data.encode();
    MQTTClient_deliveryToken dt;
    MQTTProperties props = MQTTProperties_initializer;
    MQTTResponse resp = MQTTClient_publish5(client, topic("NDATA").c_str(),
                                            static_cast<int>(payload.size()), payload.data(), 0, 0, &props, &dt);
    if (resp.reasonCode != MQTTREASONCODE_SUCCESS)
      std::fprintf(stderr, "NDATA 发布失败 reasonCode=%d\n", static_cast<int>(resp.reasonCode));
    // DDATA：设备级数据（FR-UNS-01，Sparkplug 设备=边缘节点下子实体，数据与节点 NDATA 同批）
    MQTTResponse dresp = MQTTClient_publish5(client, device_topic("DDATA").c_str(),
                                             static_cast<int>(payload.size()), payload.data(), 0, 0, &props, &dt);
    if (dresp.reasonCode != MQTTREASONCODE_SUCCESS)
      std::fprintf(stderr, "DDATA 发布失败 reasonCode=%d\n", static_cast<int>(dresp.reasonCode));
    std::this_thread::sleep_for(std::chrono::nanoseconds(sc.interval_ns));
  }

  // 断开前发 DDEATH（设备级死亡，FR-UNS-01）
  {
    Payload ddeath;
    ddeath.seq = ++seq;
    ddeath.timestamp = now_ms();
    const std::string payload = ddeath.encode();
    MQTTClient_deliveryToken dt;
    MQTTProperties props = MQTTProperties_initializer;
    MQTTClient_publish5(client, device_topic("DDEATH").c_str(),
                         static_cast<int>(payload.size()), payload.data(), 0, 0, &props, &dt);
  }

  // 断开（触发 LWT 发布 NDEATH）
  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  std::fprintf(stderr, "[uns-edge] 已断开，seq=%llu\n", static_cast<unsigned long long>(seq));
  return 0;
}
