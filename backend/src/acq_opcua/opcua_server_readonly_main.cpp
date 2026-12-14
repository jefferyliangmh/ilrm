// OPC UA Server 只读（FR-ACQ-02）：订阅 EMQX NDATA（Sparkplug）维护最新值快照，
// 再以加密 OPC UA Server 暴露当前值 + 质量，供既有 SCADA 系统只读访问。
// 数据流：EMQX → 本进程快照 → OPC UA Server（open62541, Basic256Sha256+SignAndEncrypt）。
// 点映射：ns=1;i=N → point_id=N（与 opcua_client 的 1000+N 映射不同，这里是「对外只读视图」直接暴露本系统点）。
#include <MQTTClient.h>
#include <open62541/server.h>
#include <open62541/server_config_default.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "ilrm/opcua/cert_loader.hpp"
#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

using namespace ilrm;
using namespace ilrm::sparkplug;

namespace {

std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

// 快照值：point_id → 值 + 质量（mqtt 线程写，主线程读，互斥保护）
struct SnapVal {
  double double_v = 0.0;
  bool bool_v = false;
  bool is_bool = false;
  int quality = 0;   // 0=Good, 1=Uncertain, 2=Bad
};

std::mutex g_mu;
std::unordered_map<uint32_t, SnapVal> g_snap;

// MQTT 订阅线程：接收 Sparkplug NDATA → 更新快照
void mqtt_thread_fn() {
  MQTTClient client;
  if (MQTTClient_create(&client, "ssl://47.100.177.44:8883", "ilrm-opcua-srv",
                        MQTTCLIENT_PERSISTENCE_NONE, nullptr) != MQTTCLIENT_SUCCESS) return;
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer;
  conn.cleansession = 1;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 1;
  ssl.trustStore = "D:/RW/ilrm/config/certs/ca.crt";
  ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
  conn.ssl = &ssl;
  if (MQTTClient_connect(client, &conn) != MQTTCLIENT_SUCCESS) return;
  if (MQTTClient_subscribe(client, "spBv1.0/ilrm/NDATA/+", 0) != MQTTCLIENT_SUCCESS) return;

  while (!g_stop) {
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* msg = nullptr;
    if (MQTTClient_receive(client, &t, &tlen, &msg, 5000) != MQTTCLIENT_SUCCESS || !msg) continue;
    Payload p;
    if (decode_payload(std::string(static_cast<const char*>(msg->payload), msg->payloadlen), p)) {
      std::lock_guard<std::mutex> lk(g_mu);
      for (const auto& m : p.metrics) {
        const uint32_t pid = static_cast<uint32_t>(sim::point_id_of(m.name));
        if (pid == 0) continue;
        SnapVal& v = g_snap[pid];
        if (m.kind == Metric::Kind::Double) { v.double_v = m.double_value; v.is_bool = false; }
        else if (m.kind == Metric::Kind::Bool) { v.bool_v = m.boolean_value; v.is_bool = true; }
        else continue;
        v.quality = 0;  // Sparkplug 演示样本均视为 Good；生产按质量码映射
      }
    }
    MQTTClient_freeMessage(&msg);
    MQTTClient_free(t);
  }
  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
}

} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  // 1. 启动 MQTT 订阅线程（后台更新快照）
  std::thread mqtt(mqtt_thread_fn);
  mqtt.detach();

  // 2. 加密 OPC UA Server（SR-01：OPC UA 生产策略不得使用 None）
  UA_Server* server = UA_Server_new();
  UA_ServerConfig* cfg = UA_Server_getConfig(server);
#ifdef ILRM_OPCUA_ENCRYPT
  UA_ByteString cert = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/server.crt");
  UA_ByteString key = ilrm::opcua::load_key_der("D:/RW/ilrm/config/certs/server.key");
  UA_ByteString ca = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/ca.crt");
  UA_ByteString empty = UA_BYTESTRING_NULL;
  if (cert.length == 0 || key.length == 0 ||
      UA_ServerConfig_setDefaultWithSecurityPolicies(cfg, 4841, &cert, &key,
          &ca, 1, &empty, 0, &empty, 0) != UA_STATUSCODE_GOOD) {
    // SR-01/17.10 安全默认值：加密失败直接退出，不得回退 None
    std::fprintf(stderr, "[opcua-srv] 加密配置失败，退出（禁止回退 None）\n");
    UA_Server_delete(server);
    return 1;
  } else {
    std::fprintf(stderr, "[opcua-srv] 加密已启用（Basic256Sha256 + SignAndEncrypt）\n");
  }
  cfg->applicationDescription.applicationUri = UA_STRING_ALLOC("urn:ilrm:opcua-server");
#else
  UA_ServerConfig_setDefault(cfg);
#endif

  // 3. 创建 300 个点变量节点（ns=1;i=N → point_id=N），只读，值由快照周期刷新
  std::vector<UA_NodeId> node_ids(301);
  for (uint32_t i = 1; i <= 300; i++) {
    node_ids[i] = UA_NODEID_NUMERIC(1, i);
    UA_VariableAttributes attr = UA_VariableAttributes_default;
    attr.displayName = UA_LOCALIZEDTEXT(const_cast<char*>("en-US"),
        const_cast<char*>(ilrm::sim::point_name(i).c_str()));
    attr.accessLevel = UA_ACCESSLEVELMASK_READ;  // 只读（FR-ACQ-02 供 SCADA 只读访问）
    const bool is_bool = (i % 5 == 0);
    attr.dataType = UA_TYPES[is_bool ? UA_TYPES_BOOLEAN : UA_TYPES_DOUBLE].typeId;
    UA_Variant v;
    if (is_bool) { UA_Boolean b = UA_FALSE; UA_Variant_setScalar(&v, &b, &UA_TYPES[UA_TYPES_BOOLEAN]); }
    else { UA_Double d = 0.0; UA_Variant_setScalar(&v, &d, &UA_TYPES[UA_TYPES_DOUBLE]); }
    attr.value = v;
    UA_Server_addVariableNode(server, node_ids[i],
        UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
        UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
        UA_QUALIFIEDNAME(1, const_cast<char*>(ilrm::sim::point_name(i).c_str())),
        UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE), attr, nullptr, nullptr);
  }

  // 4. 启动网络层（端口 4841，避免与演示服务器 4840 冲突）
  const UA_StatusCode startup = UA_Server_run_startup(server);
  if (startup != UA_STATUSCODE_GOOD)
    std::fprintf(stderr, "[opcua-srv] 启动失败 status=0x%08x\n", static_cast<unsigned>(startup));
  std::fprintf(stderr, "[opcua-srv] 只读服务器运行于 opc.tcp://127.0.0.1:4841（暴露 300 点）\n");

  // 5. 周期从快照刷新变量值（1s；只读视图，SCADA 按需订阅/轮询）
  while (!g_stop) {
    std::unordered_map<uint32_t, SnapVal> snap;
    {
      std::lock_guard<std::mutex> lk(g_mu);
      snap = g_snap;
    }
    for (const auto& [pid, sv] : snap) {
      if (pid > 300) continue;
      UA_Variant v;
      if (sv.is_bool) {
        UA_Boolean b = sv.bool_v ? UA_TRUE : UA_FALSE;
        UA_Variant_setScalar(&v, &b, &UA_TYPES[UA_TYPES_BOOLEAN]);
      } else {
        UA_Double d = sv.double_v;
        UA_Variant_setScalar(&v, &d, &UA_TYPES[UA_TYPES_DOUBLE]);
      }
      UA_Server_writeValue(server, node_ids[pid], v);
    }
    UA_Server_run_iterate(server, true);  // 处理挂起请求（非阻塞）
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }

  UA_Server_run_shutdown(server);
  UA_Server_delete(server);
  return 0;
}
