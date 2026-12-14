// OPC UA 客户端适配器（acq_opcua）：连接 OPC UA 服务器，读取变量并作为独立边缘节点发布 Sparkplug NDATA 到 EMQX。
// 对应 FR-ACQ-01 / 阶段 3：opcua-demo-server → acq_opcua → EMQX → hist-writer/gateway。
// 演示为轮询读取（1 Hz）；生产升级为数据变更订阅（UA_Client_MonitoredItems_createDataChanges）。
#include <open62541/client.h>
#include <open62541/client_config_default.h>
#include <open62541/client_highlevel.h>
#include <MQTTClient.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <thread>

#include "ilrm/common/sample.hpp"
#include "ilrm/opcua/cert_loader.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

#include <open62541/plugin/certificategroup_default.h>

using namespace ilrm;
using namespace ilrm::sparkplug;

namespace {

volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

constexpr const char* kEdgeId = "ilrm-opcua-1";

std::string topic(const char* kind) {
  return std::string("spBv1.0/ilrm/") + kind + "/" + kEdgeId;
}

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

uint64_t now_ms() { return now_ns() / 1'000'000ULL; }

// OPC UA 节点 ns=1;i=N → 点 ID 1000+N（演示映射）
uint64_t point_id_of_ua(UA_UInt32 numeric) { return 1000 + numeric; }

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

  // ---- 1. 连接 OPC UA 服务器（SR-01 加密；堆配置避免栈溢出）----
  UA_Client* ua = UA_Client_new();
  UA_ClientConfig* ua_cfg = UA_Client_getConfig(ua);
#ifdef ILRM_OPCUA_ENCRYPT
  UA_ByteString ua_cert = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/client.crt");
  UA_ByteString ua_key = ilrm::opcua::load_key_der("D:/RW/ilrm/config/certs/client.key");
  UA_ByteString ua_trust = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/server.crt");
  if (ua_cert.length && ua_key.length && ua_trust.length) {
    UA_ClientConfig_setDefaultEncryption(ua_cfg, ua_cert, ua_key, &ua_trust, 1, nullptr, 0);
    ua_cfg->securityMode = UA_MESSAGESECURITYMODE_SIGNANDENCRYPT;
    ua_cfg->securityPolicyUri = UA_STRING_ALLOC("http://opcfoundation.org/UA/SecurityPolicy#Basic256Sha256");
    // 演示：接受任意服务器证书（生产用 CA 验证 + ApplicationUri 校验）
    UA_CertificateGroup_AcceptAll(&ua_cfg->certificateVerification);
    std::fprintf(stderr, "[acq-opcua] 加密已启用（Basic256Sha256 + SignAndEncrypt）\n");
  } else {
    UA_ClientConfig_setDefault(ua_cfg);
    std::fprintf(stderr, "[acq-opcua] 证书加载失败，回退无加密\n");
  }
#else
  UA_ClientConfig_setDefault(ua_cfg);
#endif
  ua_cfg->clientDescription.applicationUri = UA_STRING_ALLOC("urn:ilrm:opcua-client");
  ua_cfg->timeout = 30000; // 演示服务器 1s 步进较慢，连接超时放宽到 30s
  UA_StatusCode s = UA_Client_connect(ua, "opc.tcp://127.0.0.1:4840");
  if (s != UA_STATUSCODE_GOOD) {
    std::fprintf(stderr, "[acq-opcua] OPC UA 连接失败 status=0x%08x\n", static_cast<unsigned>(s));
    UA_Client_delete(ua);
    return 1;
  }
  std::fprintf(stderr, "[acq-opcua] 已连接 OPC UA 服务器\n");

  // 3 个变量：ns=1;i=1 温度(double)、i=2 压力(double)、i=3 泵状态(bool)
  UA_NodeId node_ids[3] = {
      UA_NODEID_NUMERIC(1, 1), UA_NODEID_NUMERIC(1, 2), UA_NODEID_NUMERIC(1, 3)};

  // ---- 2. 连接 EMQX（MQTT 5，Sparkplug 边缘节点）----
  MQTTClient client;
  int rc = MQTTClient_create(&client, "ssl://47.100.177.44:8883", kEdgeId,
                             MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[acq-opcua] MQTT create 失败 rc=%d\n", rc); UA_Client_delete(ua); return 2; }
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
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "[acq-opcua] MQTT connect 失败 rc=%d\n", rc); UA_Client_delete(ua); return 3; }

  // ---- 3. NBIRTH（出生证书）----
  {
    Payload birth;
    birth.seq = 0;
    birth.timestamp = now_ms();
    for (int i = 0; i < 3; i++) {
      Metric m;
      m.name = sim::point_name(point_id_of_ua(static_cast<UA_UInt32>(i + 1)));
      m.datatype = (i == 2) ? DataType::Boolean : DataType::Double;
      birth.metrics.push_back(std::move(m));
    }
    if (!publish(client, topic("NBIRTH"), birth.encode()))
      std::fprintf(stderr, "[acq-opcua] NBIRTH 发布失败\n");
  }

  std::fprintf(stderr, "[acq-opcua] 发布到 %s\n", topic("NDATA").c_str());

  // ---- 4. 主循环：轮询读取 → NDATA ----
  uint64_t seq = 0;
  while (!g_stop) {
    Payload data;
    data.seq = ++seq;
    data.timestamp = now_ms();
    for (int i = 0; i < 3; i++) {
      UA_Variant value;
      const UA_StatusCode st = UA_Client_readValueAttribute(ua, node_ids[i], &value);
      if (st != UA_STATUSCODE_GOOD) { UA_Variant_clear(&value); continue; }
      Metric m;
      m.name = sim::point_name(point_id_of_ua(static_cast<UA_UInt32>(i + 1)));
      if (i == 2 && UA_Variant_hasScalarType(&value, &UA_TYPES[UA_TYPES_BOOLEAN])) {
        const bool b = (*static_cast<UA_Boolean*>(value.data)) == UA_TRUE;
        m = Metric::make_bool(m.name, b);
      } else if (UA_Variant_hasScalarType(&value, &UA_TYPES[UA_TYPES_DOUBLE])) {
        m = Metric::make_double(m.name, *static_cast<UA_Double*>(value.data));
      } else {
        UA_Variant_clear(&value);
        continue;
      }
      data.metrics.push_back(std::move(m));
      UA_Variant_clear(&value);
    }
    if (!data.metrics.empty()) publish(client, topic("NDATA"), data.encode());
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }

  // ---- 5. 收尾：NDEATH + 断开 ----
  Payload death;
  death.seq = ++seq;
  publish(client, topic("NDEATH"), death.encode());
  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  UA_Client_disconnect(ua);
  UA_Client_delete(ua);
  return 0;
}
